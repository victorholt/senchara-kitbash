-- kit_generators_stone.lua -- core's masonry generators (arches). Like kit_generators.lua each runs along +X from
-- x=0, centred on z=0, from y=0. An arch is a circular segment: `span` wide at y=0, `rise` high at its middle
-- (rise = span / 2 is a semicircle). docs/modding/kitbash.md "Generators".
return function(K)
    local BEVEL = { type = 'number', min = 0, max = 0.1, default = 0.02 }
    local WOBBLE = { type = 'number', min = 0, max = 0.05, default = 0 }
    local SPAN = { type = 'number', min = 0.1, default = 3, doc = 'opening width at y=0 (m)' }
    local RISE = { type = 'number', min = 0.05, default = 1.5, doc = 'opening height at its middle (m); <= span / 2' }
    local DEPTH = { type = 'number', min = 0.05, default = 2.5, doc = 'along Z (m)' }

    -- The intrados circle of a span/rise segment whose springing points are (x0, 0) and (x0 + span, 0).
    local function circle(span, rise, x0)
        assert(rise <= span / 2 + 1e-9, 'rise must be at most half the span')
        local r = (span * span / 4 + rise * rise) / (2 * rise)
        return { r = r, cx = x0 + span / 2, cy = rise - r }
    end
    local function intrados_y(c, x)
        local d = x - c.cx
        return c.cy + math.sqrt(math.max(0, c.r * c.r - d * d))
    end

    K.register_generator('core:arch_ring', {
        doc = 'The voussoirs of an arch: `blocks` boxes round the intrados from (0,0) to (span,0), each `thickness` deep radially.',
        params = { span = SPAN, rise = RISE, depth = DEPTH, thickness = { type = 'number', min = 0.02, default = 0.35 },
                   blocks = { type = 'int', min = 1, max = 64, default = 11 }, bevel = BEVEL, wobble = WOBBLE },
        expand = function(p)
            local c = circle(p.span, p.rise, 0)
            local half = math.asin(math.min(1, p.span / 2 / c.r))   -- half the arc's angle, from vertical
            local step = 2 * half / p.blocks
            -- Each box is as wide as the arc's chord at the OUTER radius, so neighbours meet at the extrados.
            local w = 2 * (c.r + p.thickness) * math.sin(step / 2)
            local parts = {}
            for i = 0, p.blocks - 1 do
                local a = math.pi / 2 + half - (i + 0.5) * step     -- from +X, counter-clockwise
                parts[#parts + 1] = { primitive = 'core:box', params = { size = { w, p.thickness, p.depth }, bevel = p.bevel, wobble = p.wobble },
                                      at = { c.cx + c.r * math.cos(a), c.cy + c.r * math.sin(a), 0 }, rot = { 0, 0, math.deg(a) - 90 } }
            end
            return parts
        end,
    })

    K.register_generator('core:arch_wall', {
        doc = 'A solid wall `length` long and `height` tall with an arch-shaped opening `span` wide centred in it.',
        params = { length = { type = 'number', min = 0.1, default = 4 }, height = { type = 'number', min = 0.05, default = 2 },
                   span = SPAN, rise = RISE, depth = DEPTH,
                   column = { type = 'number', min = 0.02, max = 2, default = 0.2, doc = 'width of the strips above the opening (m)' },
                   clearance = { type = 'number', min = 0, max = 0.5, default = 0.1, doc = 'strips stop this far above the intrados (m)' },
                   bevel = { type = 'number', min = 0, max = 0.1, default = 0 }, wobble = WOBBLE },
        expand = function(p)
            assert(p.span < p.length, 'the opening must be narrower than the wall')
            assert(p.rise + p.clearance < p.height, 'the opening must be lower than the wall')
            local x0 = (p.length - p.span) / 2
            local c = circle(p.span, p.rise, x0)
            local parts = {}
            local function strip(a, b, y)
                parts[#parts + 1] = { primitive = 'core:box', params = { size = { b - a, p.height - y, p.depth }, bevel = p.bevel, wobble = p.wobble },
                                      at = { (a + b) / 2, y, 0 } }
            end
            strip(0, x0, 0)
            local n = math.max(1, math.ceil(p.span / p.column - 1e-9))
            for i = 0, n - 1 do
                local a, b = x0 + p.span * i / n, x0 + p.span * (i + 1) / n
                local near = math.abs(a - c.cx) < math.abs(b - c.cx) and a or b   -- the strip's highest intrados point
                if a < c.cx and b > c.cx then near = c.cx end
                strip(a, b, intrados_y(c, near) + p.clearance)
            end
            strip(x0 + p.span, p.length, 0)
            return parts
        end,
    })
end
