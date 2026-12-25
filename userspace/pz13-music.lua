-- SPDX-License-Identifier: MIT
-- Tell the linked regulator how much attenuation follows it. Do not own the fader.
local common = require ("common-utils")
local key = "music:Endpoint attenuation (dB)"

SimpleEventHook {
  name = "pz13/music-volume",
  after = { "node/dsp/create-dsp-node" },
  interests = {
    EventInterest {
      Constraint { "event.type", "c", "node-added", "node-state-changed" },
      Constraint { "filter.smart.name", "=", "pz13.music", type = "pw" },
    },
    EventInterest {
      Constraint { "event.type", "c", "node-added", "node-state-changed" },
      Constraint { "pz13.music", "=", "true", type = "pw" },
    },
    EventInterest {
      Constraint { "event.type", "=", "node-params-changed" },
      Constraint { "event.subject.param-id", "=", "Props" },
      Constraint { "pz13.music", "=", "true", type = "pw" },
    },
  },
  execute = function (event)
    local nodes = common.get_object_manager ("node")
    local node = nodes:lookup { Constraint { "pz13.music", "=", "true", type = "pw" } }
    local filter = nodes:lookup { Constraint { "filter.smart.name", "=", "pz13.music", type = "pw" } }
    if not node or not filter then return end
    local gain, current
    for pod in node:iterate_params ("Props") do
      local p = pod:parse().properties
      local v = p.channelVolumes
      if v and #v == 2 then
        gain = math.min (1, p.volume or 1) * math.min (1, math.max (v[1], v[2]))
      end
    end
    for pod in filter:iterate_params ("Props") do
      local params = pod:parse().properties.params or {}
      for i = 1, #params, 2 do
        if params[i] == key then current = params[i+1] end
      end
    end
    if not gain or current == nil then return end
    local target = gain > 0 and math.min (75, math.floor (0.5 - 320 * math.log (gain, 10)) / 16) or 0
    if current ~= target then
      filter:set_param ("Props", Pod.Object {
        "Spa:Pod:Object:Param:Props", "Props",
        params = Pod.Struct { key, Pod.Float (target) },
      })
    end
  end
}:register()

-- While the filter is being created, leave players waiting for its input.
local linking = require ("linking-utils")
SimpleEventHook {
  name = "linking/pz13-music",
  after = "linking/prepare-link",
  before = "linking/link-target",
  interests = {
    EventInterest { Constraint { "event.type", "=", "select-target" } },
  },
  execute = function (event)
    local _, _, item, props, _, target = linking:unwrap_select_target_event (event)
    if not target or props["media.class"] ~= "Stream/Output/Audio" then return end
    local node = item:get_associated_proxy ("node")
    local sink = target:get_associated_proxy ("node")
    if not node or not sink then return end
    local output = node.properties["node.name"] == "pz13.music.output"
    if output ~= (sink.properties["pz13.music"] == "true") then
      event:stop_processing ()
    end
  end,
}:register ()
