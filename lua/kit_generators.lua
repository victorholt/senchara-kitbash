-- kit_generators.lua -- core's built-in kitbash generators. Each runs along +X from x=0, centred on z=0, from y=0.
return function(K)
    local BEVEL = { type = 'number', min = 0, max = 0.1, default = 0.008 }
    local WOBBLE = { type = 'number', min = 0, max = 0.05, default = 0 }

    K.register_generator('core:plank_wall', {
        doc = 'Horizontal boards stacked from y=0 with a gap between them.',
        params = { length = { type = 'number', min = 0.05, default = 1 }, height = { type = 'number', min = 0.05, default = 2.1 },
                   thickness = { type = 'number', min = 0.01, default = 0.16 }, planks = { type = 'int', min = 1, max = 64, default = 6 },
                   gap = { type = 'number', min = 0, max = 0.1, default = 0.012 }, bevel = BEVEL, wobble = WOBBLE },
        expand = function(p)
            local h = (p.height - p.gap * (p.planks - 1)) / p.planks
            assert(h > 0, 'the gaps leave no room for the planks')
            local parts = {}
            for i = 0, p.planks - 1 do
                parts[#parts + 1] = { primitive = 'core:box', params = { size = { p.length, h, p.thickness }, bevel = p.bevel, wobble = p.wobble },
                                      at = { p.length / 2, i * (h + p.gap), 0 } }
            end
            return parts
        end,
    })

    K.register_generator('core:post_frame', {
        doc = 'A bottom and a top rail, with optional posts at the start and/or end.',
        params = { length = { type = 'number', min = 0.05, default = 1 }, height = { type = 'number', min = 0.05, default = 2.5 },
                   rail = { type = 'number', min = 0.01, default = 0.2 }, thickness = { type = 'number', min = 0.01, default = 0.22 },
                   posts = { type = 'enum', values = { 'none', 'start', 'end', 'both' }, default = 'none' },
                   post_width = { type = 'number', min = 0.01, default = 0.22 },
                   bevel = { type = 'number', min = 0, max = 0.1, default = 0.02 }, wobble = WOBBLE },
        expand = function(p)
            local function box(sx, sy, x, y) return { primitive = 'core:box', params = { size = { sx, sy, p.thickness }, bevel = p.bevel, wobble = p.wobble }, at = { x, y, 0 } } end
            local parts = { box(p.length, p.rail, p.length / 2, 0), box(p.length, p.rail, p.length / 2, p.height - p.rail) }
            if p.posts == 'start' or p.posts == 'both' then parts[#parts + 1] = box(p.post_width, p.height, p.post_width / 2, 0) end
            if p.posts == 'end' or p.posts == 'both' then parts[#parts + 1] = box(p.post_width, p.height, p.length - p.post_width / 2, 0) end
            return parts
        end,
    })

    -- core:lamp_post's lantern on a column of any height; a point prop, so centred on X/Z like a primitive.
    K.register_generator('core:post_lantern', {
        doc = 'A dark iron column `column` tall topped by the brass and crystal lantern of core:lamp_post.',
        params = { column = { type = 'number', min = 0.05, default = 1.45 } },
        expand = function(p)
            local T = p.column
            local function box(size, y, mat, x, z, bevel)
                return { primitive = 'core:box', params = { size = size, bevel = bevel or 0.015 }, material = mat, at = { x or 0, y, z or 0 } }
            end
            local parts = {
                box({ 0.2, 0.06, 0.2 }, 0, 'core:dark_iron'), box({ 0.12, T, 0.12 }, 0, 'core:dark_iron', 0, 0, 0.02),
                box({ 0.16, 0.05, 0.16 }, T - 0.05, 'core:brass'), box({ 0.32, 0.05, 0.32 }, T, 'core:brass'),
                box({ 0.2, 0.32, 0.2 }, T + 0.05, 'core:crystal', 0, 0, 0.04), box({ 0.34, 0.04, 0.34 }, T + 0.37, 'core:brass', 0, 0, 0.012),
                { primitive = 'core:cylinder', params = { radius = 0.25, height = 0.12, sides = 4, top_radius = 0.03 }, material = 'core:brass', at = { 0, T + 0.41, 0 }, rot = { 0, 45, 0 } },
                box({ 0.05, 0.05, 0.05 }, T + 0.53, 'core:brass', 0, 0, 0.012),
                { primitive = 'core:cylinder', params = { radius = 0.02, height = 0.06, sides = 8, top_radius = 0 }, material = 'core:brass', at = { 0, T + 0.58, 0 } },
            }
            for _, s in ipairs({ { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } }) do
                parts[#parts + 1] = box({ 0.04, 0.32, 0.04 }, T + 0.05, 'core:brass', 0.13 * s[1], 0.13 * s[2], 0.008)
            end
            return parts
        end,
    })
end
