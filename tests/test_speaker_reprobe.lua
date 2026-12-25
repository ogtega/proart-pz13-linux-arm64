-- SPDX-License-Identifier: MIT
-- Run with Lua 5.4 from the repository root. No audio devices are opened.
local function test (change, adapters)
  local props = { ["api.alsa.card"] = "0", ["api.alsa.card.name"] = "X1P42100-ASUS-ProArt-PZ13",
                  ["api.dbus.ReserveDevice1"] = "Audio0" }
  local device = { properties = props, ["bound-id"] = 44 }
  local profiles, active = { "off", "pro-audio" }, "off"
  local classes = { 2, { "Audio/Source", 1 }, { "Audio/Sink", 1 } }
  local index = { off = 0, HiFi = 4, ["pro-audio"] = 5 }
  local nodes = {}
  if adapters then
    profiles[3], active = "HiFi", "HiFi"
    nodes[1] = { properties = { ["media.class"] = "Audio/Source" }, state = "suspended" }
  end
  function device:iterate_params (param)
    local names = param == "EnumProfile" and profiles or { active }
    local i = 0
    return function ()
      i = i + 1
      if names[i] then return { parse = function () return {properties={name=names[i],index=index[names[i]],classes=classes}} end } end
    end
  end

  local hook, timer, releases, checks = nil, nil, 0, 0
  local notices, sets = 0, 0
  Pod = { Object = function (p) return p end }
  function device:set_param (key, p)
    assert (key == "Profile" and p.save == false and p.index == (sets % 2 == 0 and 0 or 4))
    sets = sets + 1
    if change == "success" and p.index == 4 then
      nodes[2] = { properties = { ["media.class"] = "Audio/Sink" }, state = "suspended" }
    end
  end
  Log = { open_topic = function () return { notice = function (_, message)
    assert (message:find (adapters and "recreating idle" or "releasing Audio0", 1, true))
    notices = notices + 1
  end } end }
  local event = { get_subject = function () return device end }
  local rd = { state = "acquired" }
  local current, node, owner = device, nil, rd
  function rd:call (op)
    assert (op == "release")
    releases = releases + 1
    hook.execute (event)
  end
  package.loaded["common-utils"] = { get_object_manager = function (kind)
    return { lookup = function ()
      if kind == "device" then return current end
      assert (kind == "node")
      return node
    end, iterate = function ()
      local i = 0
      return function () i = i + 1; return nodes[i] end
    end }
  end }
  Plugin = { find = function () return { call = function () return owner end } end }
  Constraint, EventInterest = function (x) return x end, function (x) return x end
  function SimpleEventHook (h) return {register=function () hook = h end} end
  Core = { timeout_add = function (delay, f)
    assert (not timer and delay >= 350 and delay <= 850)
    timer = f
  end }
  Feature = { SpaDevice = { ENABLED = 1 } }
  function SpaDevice (factory)
    assert (factory == "api.alsa.enum.udev")
    return {
      connect = function (m, _, f) m.emit = f end,
      deactivate = function (m) m.stopped = true end,
      activate = function (m, _, callback)
        checks = checks + 1
        if change ~= "held" then m:emit (0, nil, nil, props) end
        if change == "removed" then current = nil end
        if change == "playing" then nodes[1].state = "running" end
        if change == "lost" then rd.state = "busy" end
        callback (m, change == "error")
        assert (m.stopped)
      end,
    }
  end
  dofile ("userspace/pz13-reprobe.lua")
  if change == "user-off" then profiles[3] = "HiFi" end
  if change == "active" then active = "pro-audio" end
  if change == "unknown" then profiles = {} end
  if change == "mismatch" then props["api.dbus.ReserveDevice1"] = "Audio1" end
  if change == "other-layout" then classes[3][2] = 2 end
  if change == "intact" then
    nodes[2] = { properties = { ["media.class"] = "Audio/Sink" }, state = "suspended" }
  end
  if change == "duplicate" then nodes[2] = nodes[1] end
  hook.execute (event)
  if change == "off" then active = "off" end
  if change == "replaced" then owner = {} end
  if change == "restored" then profiles[3] = "HiFi" end
  if change == "node" then node = {} end
  -- The replacement after the last release still gets a settle timer.
  for i = 1, 3 do
    if not timer then break end
    local f = timer
    timer = nil
    assert (f () == false)
  end
  assert (not timer and releases == (change == "missing" and 2 or 0), change)
  assert (sets == (change == "success" and 2 or change == "persistent" and 4 or 0), change)
  assert (notices == releases + sets / 2)
  assert (checks <= 2 and (change ~= "held" or checks == 2))
end

for _, case in ipairs { "missing", "user-off", "active", "unknown", "mismatch",
    "held", "replaced", "restored", "node", "removed", "lost", "error" } do
  test (case)
end

for _, case in ipairs { "success", "persistent", "intact", "other-layout", "duplicate",
    "off", "playing", "replaced", "removed", "lost", "error", "held" } do
  test (case, true)
end
