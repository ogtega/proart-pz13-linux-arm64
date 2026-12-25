-- SPDX-License-Identifier: MIT
local common = require ("common-utils")
local log = Log.open_topic ("pz13-reprobe")
local card = "X1P42100-ASUS-ProArt-PZ13"
local device_name = "alsa_card.platform-sound"
local probes, repairs = 0, 0

local function pending (device)
  local off, hifi
  for p in device:iterate_params ("EnumProfile") do
    local profile = p:parse ().properties
    if profile.name == "off" then off = profile.index
    elseif profile.name == "HiFi" then hifi = profile.index
    elseif profile.name ~= "pro-audio" then return end
  end
  if not off then return end

  local nodes = common.get_object_manager ("node")
  local match = { Constraint { "device.id", "=", tostring (device["bound-id"]) } }
  for p in device:iterate_params ("Profile") do
    local active = p:parse ().properties
    if active.name == "off" and not hifi and probes < 2 and not nodes:lookup (match) then
      return "probe"
    end
    if not hifi or active.name ~= "HiFi" or active.index ~= hifi or repairs >= 2 then return end

    -- Restrict repair to the known one-speaker, one-microphone profile.
    local classes = active.classes
    if not classes or classes[1] ~= 2 then return end
    local seen = {}
    for i = 2, 3 do
      local c = classes[i]
      if not c or (c[1] ~= "Audio/Sink" and c[1] ~= "Audio/Source") or
          seen[c[1]] ~= nil or c[2] ~= 1 then return end
      seen[c[1]] = false
    end
    for node in nodes:iterate (match) do
      local kind = node.properties["media.class"]
      if node["state"] ~= "suspended" or seen[kind] ~= false then return end
      seen[kind] = true
    end
    if not seen["Audio/Sink"] or not seen["Audio/Source"] then
      return "nodes", off, hifi
    end
  end
end

local function schedule (device, plugin, name, rd, delay)
  local function check ()
    local current = common.get_object_manager ("device"):lookup {
      Constraint { "device.name", "=", device_name }
    }
    if current == device and rd["state"] == "acquired" and
        plugin:call ("get-reservation", name) == rd then
      return pending (device)
    end
  end
  Core.timeout_add (delay, function ()
    local action = check ()
    if not action then return false end
    -- Another session's streams are invisible here. Ask ALSA about busy PCMs.
    local monitor = SpaDevice ("api.alsa.enum.udev", {})
    if not monitor then return false end
    local free = false
    local number = device.properties["api.alsa.card"]
    monitor:connect ("create-object", function (_, _, _, _, props)
      if props["api.alsa.card"] == number and props["api.alsa.card.name"] == card then
        free = true
      end
    end)
    monitor:activate (Feature.SpaDevice.ENABLED, function (m, err)
      m:deactivate (Feature.SpaDevice.ENABLED)
      local still, off, hifi = check ()
      if err or still ~= action then return end
      if action == "probe" then probes = probes + 1 else repairs = repairs + 1 end
      if free and action == "probe" then
        -- The stock ALSA monitor reacquires on available and probes on acquired.
        log:notice ("PZ13 HiFi missing, releasing " .. name .. " for a new probe")
        rd:call ("release")
        return
      end
      if free then
        -- Reapplying the active index alone does not recreate failed adapters.
        local function profile (index)
          return Pod.Object { "Spa:Pod:Object:Param:Profile", "Profile", index = index, save = false }
        end
        local disable, enable = profile (off), profile (hifi)
        log:notice ("PZ13 HiFi incomplete, recreating idle audio nodes")
        device:set_param ("Profile", disable)
        device:set_param ("Profile", enable)
      end
      if (action == "probe" and probes < 2) or (action == "nodes" and repairs < 2) then
        schedule (device, plugin, name, rd, math.random (450, 850))
      end
    end)
    return false
  end)
end

SimpleEventHook {
  name = "pz13/reprobe",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "device-added" },
      Constraint { "device.name", "=", device_name },
      Constraint { "api.alsa.card.name", "=", card },
    },
  },
  execute = function (event)
    local device = event:get_subject ()
    local number = device.properties["api.alsa.card"]
    local name = device.properties["api.dbus.ReserveDevice1"]
    local plugin = Plugin.find ("reserve-device")
    if not plugin or not number or name ~= "Audio" .. number then return end
    local rd = plugin:call ("get-reservation", name)
    if not rd or rd["state"] ~= "acquired" then return end
    -- Allow normal node creation to settle and stagger competing sessions.
    schedule (device, plugin, name, rd, math.random (350, 700))
  end
}:register()
