-- SPDX-License-Identifier: MIT
-- Diagnostic pz13check PCM only. Metadata schedules links. The ALSA
-- transfer check independently decides whether it can pass samples.
local linking = require ("linking-utils")
local common = require ("common-utils")
local cycles = {}
local drain_us = 180000

local function diagnostic (p)
  return p["api.alsa.path"] == "pz13check" and p["device.profile.name"] == "HiFi: Speaker: sink"
      and p["api.alsa.card.name"] == "X1P42100-ASUS-ProArt-PZ13"
      and p["node.name"] == "alsa_output.platform-sound.HiFi__Speaker__sink"
end

-- A fault can cause several state changes and a new target selection.
local function report_loss (event, item, src, sink)
  local flags = linking:get_flags (item.id)
  local serial = sink.properties["object.serial"]
  if serial and flags.pz13_failed == serial then return end
  flags.pz13_failed = serial
  linking.sendClientError (event, src, -5, "Speaker feedback lost")
end

local function player (si, target)
  if si.properties["media.class"] == "Stream/Output/Audio" and
      linking:get_flags (si.id).peer_id == target.id then
    local src = si:get_associated_proxy ("node")
    if src and src.properties["node.name"] ~= "silence.pz13" then return src end
  end
end

-- Deactivating a sink can leave an already linked player waiting forever.
SimpleEventHook {
  name = "node/pz13-fault",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "node-state-changed" },
      Constraint { "media.class", "=", "Audio/Sink" },
    },
  },
  execute = function (event)
    local sink = event:get_subject ()
    if sink.properties["pz13.fault"] ~= "true" or not diagnostic (sink.properties) then return end
    local om = event:get_source ():call ("get-object-manager", "session-item")
    local target = om:lookup {
      type = "SiLinkable",
      Constraint { "node.id", "=", tostring (sink["bound-id"]) },
    }
    if not target then return end
    for si in om:iterate { type = "SiLinkable" } do
      local src = player (si, target)
      if src then report_loss (event, si, src, sink) end
    end
  end
}:register ()

SimpleEventHook {
  name = "linking/pz13-prime",
  after = "linking/pz13-downmix",
  before = "linking/link-target",
  interests = {
    EventInterest { Constraint { "event.type", "=", "select-target" } },
  },
  execute = function (event)
    local source, om, item, p, _, target = linking:unwrap_select_target_event (event)
    if not target or p["media.class"] ~= "Stream/Output/Audio" then return end
    local sink = target:get_associated_proxy ("node")
    local src = item:get_associated_proxy ("node")
    if not sink or not src then return end
    local props = sink.properties
    if not diagnostic (props) then return end
    if props["pz13.fault"] == "true" then
      event:stop_processing ()
      report_loss (event, item, src, sink)
      return
    end
    local id, serial = sink["bound-id"], props["object.serial"]
    local meta = common.get_object_manager ("metadata"):lookup {
      Constraint { "metadata.name", "=", "settings" }
    }
    local function token (key)
      return meta and meta:find (id, key)
    end
    local c = cycles[serial]
    -- Build the silent stream while the readers start. Only its own
    -- acknowledgement can release it, never a previous reader's token.
    if src.properties["node.name"] == "silence.pz13" then
      if c and c.silence and src.properties["pz13.prime"] == c.request then
        if c.armed and token ("pz13.armed") == c.request then return end
        c.waiting = item
      end
      event:stop_processing ()
      return
    end
    local function ready (armed)
      if not armed or sink.state ~= "running" then return false end
      local value = token ("pz13.ready")
      local prepare = value and value:match ("^" .. serial .. ":([1-9]%d*)$")
      if not prepare or tonumber (prepare) >= 65535 then return false end
      if not c then return armed:match ("^(%d+):%d+$") == serial end
      return c.silence and c.armed and armed == c.request and c.old ~= value and
          (not c.prepare or c.prepare == value)
    end
    if ready (token ("pz13.armed")) then
      -- Cover players shorter than one state check.
      if c then c.release = GLib.get_monotonic_time () + drain_us end
      return
    end
    -- Holding the event open would block linking the silent stream too.
    event:stop_processing ()
    if c then
      if c.release then
        linking.sendClientError (event, src, -5, "Speaker feedback unavailable")
      else
        c.pending[item.id] = item
      end
      return
    end
    local request = serial .. ":" .. tostring (GLib.get_monotonic_time ())
    c = { pending = { [item.id] = item }, old = token ("pz13.ready"), request = request }
    cycles[serial] = c
    local sent, suspending, starting = false, false, false
    local deadline = GLib.get_monotonic_time () + 400000
    local function poll ()
      -- The sink can idle before both sensor readers finish closing.
      local armed = token ("pz13.armed")
      -- A fault during the previous close can strand unlinked players here.
      local fault = sink.properties["pz13.fault"] == "true"
      local abort = fault or GLib.get_monotonic_time () >= deadline
      -- Allow one extra baseline interval for a reader starting from cold.
      -- This acknowledgement never releases the silent link.
      if sent and not abort and not c.armed and armed ~= request then
        local claimed = not armed and token ("pz13.starting") == request
        if starting and not claimed then abort = true end
        if not starting and claimed then
          starting = true
          deadline = deadline + 400000
        end
      end
      if not abort and meta and not sent and not armed then
        -- Drop a paused DSP graph before the next observation starts.
        if sink.state == "idle" and not suspending then
          sink:send_command ("Suspend")
          suspending = true
        elseif sink.state == "suspended" then
          meta:set (id, "pz13.request", "Spa:String", request)
          sent = true
          c.silence = LocalModule ("libpipewire-module-loopback", string.format ([[
            audio.channels = 2 audio.position = [ FL FR ]
            capture.props = { node.name=empty.pz13 node.autoconnect=false node.passive=true node.dont-reconnect=true media.class=Stream/Input/Audio }
            playback.props = { node.name=silence.pz13 pz13.prime="%s" node.dont-fallback=true node.dont-reconnect=true target.object=alsa_output.platform-sound.HiFi__Speaker__sink node.latency=480/48000 }
          ]], request), {})
        end
      elseif not abort and sent and not c.armed and armed == request then
        c.armed = true
        local si = c.waiting
        c.waiting = nil
        if si and om:lookup { Constraint { "id", "=", si.id, type = "gobject" } } == si then
          source:call ("push-event", "select-target", si, nil)
        end
      end
      local failed = abort or not ready (armed)
      if failed and not abort and (not c.armed or armed == request) then return true end
      if failed then c.silence = nil end
      if sent and token ("pz13.request") == request then
        meta:set (id, "pz13.request", nil, nil)
      end
      c.prepare = token ("pz13.ready")
      c.release = GLib.get_monotonic_time () + drain_us
      for key, si in pairs (c.pending) do
        local current = om:lookup { Constraint { "id", "=", key, type = "gobject" } }
        if current == si then
          if failed then
            local node = current:get_associated_proxy ("node")
            if node then
              if fault then
                report_loss (event, current, node, sink)
              else
                linking.sendClientError (event, node, -5, "Speaker feedback unavailable")
              end
            end
          else
            source:call ("push-event", "select-target", current, nil)
          end
        end
      end
      c.pending = {}
      Core.timeout_add (20, function ()
        -- Renew the silent link only for a running player on this prepare.
        if sink.properties["pz13.fault"] ~= "true" and ready (token ("pz13.armed")) then
          local now = GLib.get_monotonic_time ()
          for si in om:iterate { type = "SiLinkable" } do
            local src = player (si, target)
            if src and src.state == "running" then
              c.release = now + drain_us
              break
            end
          end
          if now < c.release then return true end
        end
        cycles[serial] = nil
        c.silence = nil
        return false
      end)
      return false
    end
    -- A suspended sink can request its reader in this event. Keep Suspend
    -- and all retries on the timer when a previous graph is still closing.
    if sink.state ~= "suspended" or poll () then Core.timeout_add (5, poll) end
  end
}:register ()
