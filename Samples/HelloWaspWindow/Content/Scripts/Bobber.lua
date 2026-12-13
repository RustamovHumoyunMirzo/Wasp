-- SPDX-License-Identifier: GPL-3.0-or-later
-- SPDX-FileCopyrightText: 2026 The Wasp Authors

-- A Lua behavior (Scripting/Lua/README.md): turns its object and bobs it up
-- and down. Edit this file while HelloWaspWindow runs (the copy next to the
-- executable) and the change applies within half a second.
local Bobber = wasp.behavior("Bobber", {
    requires = "Transform",
    properties = {
        { name = "turnSpeed", default = 0.3, tooltip = "Radians per second" },
        { name = "height", default = 0.15, tooltip = "Bob amplitude" },
        { name = "period", default = 2.0, tooltip = "Seconds per bob" },
    },
})

function Bobber:onStart()
    self.time = 0
    self.base = self.owner.position:copy()
end

function Bobber:onUpdate(dt)
    self.time = self.time + dt
    local o = self.owner
    o.rotation = wasp.quatAxisAngle(wasp.vec3(0, 1, 0), self.time * self.turnSpeed)
    o.position = self.base + wasp.vec3(0, self.height * math.sin(self.time * 2 * math.pi / self.period), 0)
end
