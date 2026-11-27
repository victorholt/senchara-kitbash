-- kit_primitives.lua -- core's built-in kitbash primitives. Each stands on y=0, centred on X and Z.
return function(K)
    local V = KitMath.v
    local WOBBLE = { type = 'number', min = 0, max = 0.1, default = 0, doc = 'hand-made unevenness (m)' }

    K.register_primitive('core:box', {
        doc = 'A box; bevel chamfers every edge (clamped below half the smallest side).',
        params = { size = { type = 'vec3', min = 0.001, doc = 'width, height, depth (m)' },
                   bevel = { type = 'number', min = 0, max = 0.5, default = 0 },
                   smooth = { type = 'bool', default = false, doc = 'soft, pillowed shading (a worn stone, a bar)' },
                   wobble = WOBBLE },
        build = function(p, box)
            local h = { p.size[1] / 2, p.size[2] / 2, p.size[3] / 2 }
            local b = math.min(p.bevel, 0.49 * math.min(h[1], h[2], h[3]))
            local c = V(0, h[2], 0)
            local function P(a) return V(a[1], a[2] + h[2], a[3]) end
            -- smooth: a corner's normal leans toward it by (offset / half size)^2, the same at every face sharing it
            local function lean(q, half)
                local t = q / half
                return (t < 0 and -1 or 1) * t * t
            end
            local e = { face = function(_, pts, flat)
                local normals
                if p.smooth then
                    normals = {}
                    for k, q in ipairs(pts) do
                        normals[k] = KitMath.norm(V(lean(q.x, h[1]), lean(q.y - h[2], h[2]), lean(q.z, h[3])))
                    end
                end
                box:face(pts, flat, normals)
            end }
            for axis = 1, 3 do
                local u, w = axis % 3 + 1, (axis + 1) % 3 + 1
                for _, s in ipairs({ -1, 1 }) do
                    local pts = {}
                    for _, q in ipairs({ { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } }) do
                        local a = {}
                        a[axis], a[u], a[w] = s * h[axis], q[1] * (h[u] - b), q[2] * (h[w] - b)
                        pts[#pts + 1] = P(a)
                    end
                    e:face(KitMesh.orient(pts, c), true)
                end
            end
            if b <= 0 then return end
            for along = 1, 3 do
                local a1, a2 = along % 3 + 1, (along + 1) % 3 + 1
                for _, s1 in ipairs({ -1, 1 }) do
                    for _, s2 in ipairs({ -1, 1 }) do
                        local function pt(x1, x2, sc)
                            local a = {}
                            a[a1], a[a2], a[along] = s1 * x1, s2 * x2, sc * (h[along] - b)
                            return P(a)
                        end
                        e:face(KitMesh.orient({ pt(h[a1], h[a2] - b, -1), pt(h[a1] - b, h[a2], -1),
                                                pt(h[a1] - b, h[a2], 1), pt(h[a1], h[a2] - b, 1) }, c), false)
                    end
                end
            end
            for _, sx in ipairs({ -1, 1 }) do
                for _, sy in ipairs({ -1, 1 }) do
                    for _, sz in ipairs({ -1, 1 }) do
                        local s = { sx, sy, sz }
                        local function pt(i)
                            local a = {}
                            for k = 1, 3 do a[k] = s[k] * (k == i and h[k] or h[k] - b) end
                            return P(a)
                        end
                        e:face(KitMesh.orient({ pt(1), pt(2), pt(3) }, c), false)
                    end
                end
            end
        end,
    })

    K.register_primitive('core:wedge', {
        doc = 'A ramp: full height at -Z falling to 0 at +Z.',
        params = { size = { type = 'vec3', min = 0.001, doc = 'width, height, depth (m)' }, wobble = WOBBLE },
        build = function(p, e)
            local hx, sy, hz = p.size[1] / 2, p.size[2], p.size[3] / 2
            local c = V(0, sy / 3, -hz / 3)
            local A, B, C, D = V(-hx, 0, -hz), V(hx, 0, -hz), V(hx, 0, hz), V(-hx, 0, hz)
            local E, F = V(-hx, sy, -hz), V(hx, sy, -hz)
            e:face(KitMesh.orient({ A, B, C, D }, c), true)
            e:face(KitMesh.orient({ A, B, F, E }, c), true)
            e:face(KitMesh.orient({ E, F, C, D }, c), true)
            e:face(KitMesh.orient({ A, E, D }, c), true)
            e:face(KitMesh.orient({ B, F, C }, c), true)
        end,
    })

    K.register_primitive('core:cylinder', {
        doc = 'An upright prism with `sides` faces; caps are flat. `top_radius` tapers it (0 makes a pyramid/cone).',
        params = { radius = { type = 'number', min = 0.001 }, height = { type = 'number', min = 0.001 },
                   sides = { type = 'int', min = 3, max = 32, default = 8 },
                   top_radius = { type = 'number', min = -1, default = -1, doc = 'top ring radius (m); negative = radius' },
                   smooth = { type = 'bool', default = false, doc = 'round shading on the sides (caps stay flat)' },
                   wobble = WOBBLE },
        build = function(p, e)
            local n, h = p.sides, p.height
            local t = p.top_radius < 0 and p.radius or p.top_radius
            local function ring(r, y, i)
                local a = 2 * math.pi * (i - 1) / n
                return V(math.cos(a) * r, y, math.sin(a) * r)
            end
            local c = V(0, h / 2, 0)
            local slope = (p.radius - t) / h
            local top, bot = {}, {}
            for i = 1, n do
                local j = i % n + 1
                local side = { ring(p.radius, 0, i), ring(p.radius, 0, j) }
                if t > 0 then
                    side[3], side[4] = ring(t, h, j), ring(t, h, i)
                else
                    side[3] = V(0, h, 0)
                end
                KitMesh.orient(side, c)
                local normals
                if p.smooth then   -- the cone's own normal at each corner's angle; the apex takes the face's middle
                    normals = {}
                    local mid = 2 * math.pi * (i - 0.5) / n
                    for k, q in ipairs(side) do
                        local a = (q.x * q.x + q.z * q.z > 1e-12) and math.atan(q.z, q.x) or mid
                        normals[k] = KitMath.norm(V(math.cos(a), slope, math.sin(a)))
                    end
                end
                e:face(side, false, normals)
                top[i], bot[i] = ring(t, h, i), ring(p.radius, 0, i)
            end
            if t > 0 then e:face(KitMesh.orient(top, c), true) end
            e:face(KitMesh.orient(bot, c), true)
        end,
    })

    -- A turned solid (dungeon awe r3, 2026-11-19): balusters, urns, column shafts with base and capital mouldings, a
    -- robed figure's flare, a dome. Each profile segment is a ring of quads (a triangle where a radius is 0); a point's
    -- normal is the average of its two segments' unless they meet sharper than ~50 degrees (a crease stays crisp).
    K.register_primitive('core:lathe', {
        doc = 'A turned solid: `profile` [radius, y] points from bottom to top, revolved round Y.',
        params = { profile = { type = 'list', of = { type = 'vec2', min = 0 }, min_items = 2, max_items = 48,
                               default = { { 0.15, 0 }, { 0.15, 0.08 }, { 0.07, 0.45 }, { 0.12, 0.85 }, { 0.06, 0.95 }, { 0, 1 } },
                               doc = '[radius, y] from the bottom up (m); a radius of 0 closes the end (default: a baluster)' },
                   sides = { type = 'int', min = 3, max = 32, default = 12 },
                   squash = { type = 'number', min = 0.1, max = 1, default = 1, doc = 'depth (Z) scale: an oval section' },
                   smooth = { type = 'bool', default = true, doc = 'round shading (creases sharper than ~50 degrees stay)' },
                   wobble = WOBBLE },
        build = function(p, e)
            local pr, n, sq = p.profile, p.sides, p.squash
            local seg = {}   -- each segment's outward 2D normal (nr, ny): the profile runs upward, so it is (dy, -dr)
            for k = 1, #pr - 1 do
                local dr, dy = pr[k + 1][1] - pr[k][1], pr[k + 1][2] - pr[k][2]
                local l = math.sqrt(dr * dr + dy * dy)
                seg[k] = l > 1e-9 and { dy / l, -dr / l } or false
            end
            local function nrm(k, s)   -- point k's normal on segment s
                local a, b = seg[s], seg[k == s and s - 1 or s + 1]
                if not a then return { 0, 1 } end
                if b and a[1] * b[1] + a[2] * b[2] > 0.64 then
                    local x, y = a[1] + b[1], a[2] + b[2]
                    local l = math.sqrt(x * x + y * y)
                    return { x / l, y / l }
                end
                return a
            end
            local function ang(i) return 2 * math.pi * (i - 1) / n end
            local function at(q, i) return V(math.cos(ang(i)) * q[1], q[2], math.sin(ang(i)) * q[1] * sq) end
            local function n3(m, i) return KitMath.norm(V(math.cos(ang(i)) * m[1], m[2], math.sin(ang(i)) * m[1] / sq)) end
            for k = 1, #pr - 1 do
                local a, b = pr[k], pr[k + 1]
                if seg[k] and (a[1] > 0 or b[1] > 0) then
                    local na, nb = nrm(k, k), nrm(k + 1, k)
                    for i = 1, n do
                        local j = i % n + 1
                        local pts, ns = {}, {}
                        local function add(q, m, ii) pts[#pts + 1], ns[#ns + 1] = at(q, ii), n3(m, ii) end
                        add(a, na, i)
                        if a[1] > 0 then add(a, na, j) end
                        add(b, nb, j)
                        if b[1] > 0 then add(b, nb, i) end
                        local mid = 2 * math.pi * (i - 0.5) / n
                        local s = seg[k]   -- the inward reference: the face's middle stepped in along its normal
                        local cr, cy = (a[1] + b[1]) / 2 * math.cos(math.pi / n) - s[1] * 0.01, (a[2] + b[2]) / 2 - s[2] * 0.01
                        local ref = V(math.cos(mid) * cr, cy, math.sin(mid) * cr * sq)
                        local first = pts[1]
                        KitMesh.orient(pts, ref)
                        if pts[1] ~= first then   -- orient reversed the polygon: reverse its normals to match
                            for x = 1, math.floor(#ns / 2) do ns[x], ns[#ns + 1 - x] = ns[#ns + 1 - x], ns[x] end
                        end
                        e:face(pts, false, p.smooth and ns or nil)
                    end
                end
            end
            local function cap(q, up)
                if q[1] <= 0 then return end
                local ring = {}
                for i = 1, n do ring[i] = at(q, i) end
                e:face(KitMesh.orient(ring, V(0, q[2] - (up and 1 or -1), 0)), true)
            end
            cap(pr[1], false)
            cap(pr[#pr], true)
        end,
    })
end
