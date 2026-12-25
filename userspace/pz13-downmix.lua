-- SPDX-License-Identifier: MIT
-- Normalize the stream's channel matrix before linking it to the PZ13 speakers.
local linking = require ("linking-utils")
local common = require ("common-utils")

local function speaker (target)
  local node = target:get_associated_proxy ("node")
  if not node then return false end
  local p = node.properties
  if p["media.class"] ~= "Audio/Sink" then return false end
  if p["node.name"] == "pz13.music.input" then
    return p["filter.smart.name"] == "pz13.music" and p["filter.smart"] == "true"
  end
  -- Match the ALSA monitor's .2 through .99 suffixes, as in the EQ rule.
  local name = p["node.name"] or ""
  local base, suffix = name:match ("^(.*)%.([1-9]%d?)$")
  if suffix and suffix ~= "1" then name = base end
  return p["api.alsa.card.name"] == "X1P42100-ASUS-ProArt-PZ13"
     and p["device.profile.name"] == "HiFi: Speaker: sink"
     and name == "alsa_output.platform-sound.HiFi__Speaker__sink"
end

local function preferred (value)
  -- Negotiated media IDs can also be wrapped in Choice.None.
  if type (value) == "table" and (value.pod_type == "Choice.None" or
      value.pod_type == "Choice.Enum" or value.pod_type == "Choice.Range") then
    return value[1]
  end
  return value
end

local function pcm_channels (pod)
  local f = pod:parse ().properties
  if preferred (f.mediaType) ~= "audio" or preferred (f.mediaSubtype) ~= "raw" then return end
  local count = preferred (f.channels)
  return type (count) == "number" and count or 0
end

local function multichannel (node)
  -- An encoded alternative can precede or follow the preferred PCM layout.
  for p in node:iterate_params ("EnumFormat") do
    local count = pcm_channels (p)
    if count then return count > 2 end
  end
  return false
end

local function normalization (node)
  for p in node:iterate_params ("Props") do
    local params = p:parse().properties.params or {}
    for i = 1, #params, 2 do
      if params[i] == "channelmix.normalize" then return params[i+1] end
    end
  end
end

local function update (node, flags, enable)
  if node.properties["channelmix.normalize"] ~= nil then return end
  -- PipeWire keeps the player and its Props across WirePlumber restarts.
  -- Match the serial too, since another player can reuse the node ID.
  local metadata = common.get_object_manager ("metadata"):lookup {
    Constraint { "metadata.name", "=", "settings" },
  }
  local id, serial = node ["bound-id"], node.properties["object.serial"]
  local key = "pz13.downmix"
  if enable then
    if normalization (node) ~= false then return end
  elseif not flags.pz13_normalized and
      not (metadata and serial and metadata:find (id, key) == serial) then
    return
  end
  node:set_param ("Props", Pod.Object {
    "Spa:Pod:Object:Param:Props", "Props",
    params = Pod.Struct { "channelmix.normalize", enable },
  })
  flags.pz13_normalized = enable
  if metadata and serial then
    metadata:set (id, key, enable and "Spa:Id" or nil, enable and serial or nil)
  end
end

SimpleEventHook {
  name = "linking/pz13-downmix",
  after = "linking/prepare-link",
  before = "linking/link-target",
  interests = {
    EventInterest { Constraint { "event.type", "=", "select-target" } },
  },
  execute = function (event)
    local _, _, item, props, flags, target = linking:unwrap_select_target_event (event)
    if not target or props["media.class"] ~= "Stream/Output/Audio" then return end
    local node = item:get_associated_proxy ("node")
    if not node then return end
    flags.pz13_speaker = not flags.can_passthrough and speaker (target) and target.id
    update (node, flags, flags.pz13_speaker and multichannel (node))
  end,
}:register ()

-- A client can renegotiate on the same link without selecting a new target.
SimpleEventHook {
  name = "node/pz13-format",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "node-params-changed" },
      Constraint { "event.subject.param-id", "c", "EnumFormat", "Format" },
      Constraint { "media.class", "=", "Stream/Output/Audio" },
    },
  },
  execute = function (event)
    local node = event:get_subject ()
    local om = event:get_source ():call ("get-object-manager", "session-item")
    local item = om:lookup {
      type = "SiLinkable",
      Constraint { "node.id", "=", tostring (node ["bound-id"]) },
    }
    if not item then return end
    local flags = linking:get_flags (item.id)
    if not flags.pz13_speaker or flags.peer_id ~= flags.pz13_speaker then return end
    -- Enable before the first surround buffer. Keep it on while the old
    -- surround format is still running, then recheck the negotiated format.
    if event:get_properties () ["event.subject.param-id"] == "EnumFormat" then
      if multichannel (node) then update (node, flags, true) end
      return
    end
    for pod in node:iterate_params ("Format") do
      update (node, flags, (pcm_channels (pod) or 0) > 2)
    end
  end,
}:register ()
