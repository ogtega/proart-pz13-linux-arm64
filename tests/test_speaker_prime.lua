-- SPDX-License-Identifier: MIT
-- Run with Lua 5.4 from the repository root. No audio devices are opened.
local hook, fault, poll, errors, tokens, flags, retry, drain
local now = 100
local sink = { ["bound-id"] = 40, state = "suspended", properties = {
  ["object.serial"] = "71", ["api.alsa.path"] = "pz13check",
  ["api.alsa.card.name"] = "X1P42100-ASUS-ProArt-PZ13",
  ["device.profile.name"] = "HiFi: Speaker: sink",
  ["node.name"] = "alsa_output.platform-sound.HiFi__Speaker__sink",
} }
local items = {}
local target = { id = 40, get_associated_proxy = function () return sink end }
local om = {
  lookup = function (_, query)
    if query[1][1] == "node.id" then return target end
    return items[query[1][3]]
  end,
  iterate = function ()
    local i = 0
    return function () i = i + 1; return items[i] end
  end,
}
local meta = {}
function meta:find (_, key) return tokens[key] end
function meta:set (_, key, _, value) tokens[key] = value end
package.loaded["common-utils"] = { get_object_manager = function ()
  return { lookup = function () return meta end }
end }
package.loaded["linking-utils"] = {
  get_flags = function (_, id) return flags[id] end,
  unwrap_select_target_event = function (_, event)
    return { call = function (_, method, name, item)
      assert (method == "push-event" and name == "select-target" and not retry)
      retry = item
    end }, om, event.item, { ["media.class"] = "Stream/Output/Audio" }, nil, target
  end,
  sendClientError = function (_, node, code, reason)
    local expected = sink.properties["pz13.fault"] == "true" and "lost" or "unavailable"
    assert (code == -5 and reason == "Speaker feedback " .. expected)
    errors[node] = (errors[node] or 0) + 1
  end,
}
function Constraint (t) return t end
function EventInterest (t) return t end
function SimpleEventHook (t)
  if t.name == "linking/pz13-prime" then hook = t.execute end
  if t.name == "node/pz13-fault" then fault = t.execute end
  return { register = function () end }
end
GLib = { get_monotonic_time = function () return now end }
Core = { timeout_add = function (ms, callback)
  if ms == 5 then poll = callback end
  if ms == 20 then drain = callback end
end }
function LocalModule (_, config)
  assert (config:match ('pz13.prime="([^"]+)"') == tokens["pz13.request"])
  return {}
end

for _, phase in ipairs ({ "closing", "requested", "ready" }) do
  dofile ("userspace/pz13-prime.lua")
  errors, tokens, poll = {}, { ["pz13.armed"] = "71:9" }, nil
  sink.state, sink.properties["pz13.fault"], sink.properties["object.serial"] = "suspended", nil, "71"
  flags = { { peer_id = 40 }, { peer_id = 41 } }
  for id = 1, 2 do
    items[id] = { id = id, properties = { ["media.class"] = "Stream/Output/Audio" },
        get_associated_proxy = function (self) return self end }
    hook ({ item = items[id], stop_processing = function () end })
  end
  assert (poll () and not tokens["pz13.request"])
  if phase ~= "closing" then
    tokens["pz13.armed"] = nil
    assert (poll () and tokens["pz13.request"])
  end
  if phase == "ready" then
    tokens["pz13.armed"] = tokens["pz13.request"]
    assert (poll ())
    sink.state, tokens["pz13.ready"] = "running", "71:2"
  end
  -- A signaled failure must win even when readiness arrives in the same tick.
  sink.properties["pz13.fault"] = "true"
  local event = { get_subject = function () return sink end,
      get_source = function () return { call = function () return om end } end }
  fault (event)
  fault (event)
  assert (errors[items[1]] == 1 and not errors[items[2]])
  assert (poll () == false and not tokens["pz13.request"])
  local stopped = false
  hook ({ item = items[1], stop_processing = function () stopped = true end })
  assert (stopped)
  assert (errors[items[1]] == 1 and errors[items[2]] == 1)
  sink.properties["object.serial"] = "72"
  fault (event)
  assert (errors[items[1]] == 2 and errors[items[2]] == 1)
end

for _, mode in ipairs ({ "missing", "stale", "late", "withdrawn", "expired", "cold" }) do
  dofile ("userspace/pz13-prime.lua")
  sink.state, sink.properties["pz13.fault"] = "suspended", nil
  tokens, errors, retry = {}, {}, nil
  hook ({ item = items[1], stop_processing = function () end })
  local request = assert (tokens["pz13.request"])
  assert (poll () and tokens["pz13.request"] == request and not retry)
  if mode ~= "missing" then tokens["pz13.starting"] = mode == "stale" and "72:9" or request end
  if mode ~= "late" then assert (poll () and not retry) end
  if mode == "withdrawn" then
    tokens["pz13.starting"] = nil
  else
    now = now + 400000
  end
  if mode == "expired" or mode == "cold" then
    assert (poll () and not retry)
    now = now + 399999
    tokens["pz13.armed"] = request
    assert (poll () and not retry)
    sink.state, tokens["pz13.ready"] = "running", "72:3"
    if mode == "expired" then now = now + 1 end
  end
  assert (not poll () and not tokens["pz13.request"])
  if mode == "cold" then assert (retry == items[1] and not next (errors))
  else assert (not retry and errors[items[1]] == 1) end
end

-- Creating the loopback can finish before or after the reader's reply.
for _, order in ipairs ({ "link", "reply", "removed" }) do
  dofile ("userspace/pz13-prime.lua")
  sink.state, sink.properties["pz13.fault"] = "suspended", nil
  tokens, retry = {}, nil
  hook ({ item = items[1], stop_processing = function () end })
  assert (poll () and tokens["pz13.request"])
  local link = { id = 3, properties = { ["node.name"] = "silence.pz13" },
    get_associated_proxy = function (self) return self end }
  items[3] = link
  local function held (request)
    link.properties["pz13.prime"] = request
    local stopped = false
    hook ({ item = link, stop_processing = function () stopped = true end })
    return stopped
  end
  local request = tokens["pz13.request"]
  if order ~= "reply" then assert (held (request)) end
  if order == "removed" then items[3] = nil end
  tokens["pz13.armed"] = "72:9"
  assert (poll () and not retry)
  tokens["pz13.armed"] = request
  assert (poll ())
  assert (retry == (order == "link" and link or nil))
  assert (held ("72:9") and not held (request))
  tokens["pz13.armed"] = nil
  assert (held (request))
end

for _, stop in ipairs ({ "idle", "moved", "fault", "withdrawn", "prepare" }) do
  dofile ("userspace/pz13-prime.lua")
  sink.state, sink.properties["pz13.fault"] = "suspended", nil
  tokens, retry, drain = {}, nil, nil
  flags = { { peer_id = 40 }, { peer_id = 41 }, { peer_id = 40 } }
  items[3] = { id = 3, properties = { ["media.class"] = "Stream/Output/Audio",
      ["node.name"] = "silence.pz13" }, get_associated_proxy = function (self) return self end }
  for _, si in ipairs (items) do si.state = "running" end
  hook ({ item = items[1], stop_processing = function () end })
  assert (poll ())
  tokens["pz13.armed"] = tokens["pz13.request"]
  assert (poll ())
  sink.state, tokens["pz13.ready"] = "running", "72:4"
  assert (not poll () and retry == items[1])
  now = now + 200000
  assert (drain ())
  if stop == "idle" or stop == "moved" then
    if stop == "idle" then items[1].state = "idle" else flags[1].peer_id = 41 end
    now = now + 179999
    assert (drain ())
    now = now + 1
  elseif stop == "fault" then sink.properties["pz13.fault"] = "true"
  elseif stop == "withdrawn" then tokens["pz13.armed"] = nil
  else tokens["pz13.ready"] = "72:5" end
  assert (not drain ())
end
