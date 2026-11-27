-- kit_mesh.lua -- KitMesh: primitive instances (kit space) -> triangle arrays grouped by material.
-- Steps (spec §3): emit faces, drop hidden faces (coplanar, opposite, fully covered by another part's face), wobble
-- vertices by a hash of their position (shared corners move together, so no cracks -- only when both parts use the
-- same wobble; a different amount moves the same corner differently), box-UV at the material's texel
-- density (pre-wobble positions, so textures do not swim), fan-triangulate. Output triangles are COUNTER-CLOCKWISE
-- seen from outside; the GLB writer reverses them for Godot's clockwise front faces.
local KM = { LAYER_PX = 512 }
local V, add, sub, dot, cross, norm, scale = KitMath.v, KitMath.add, KitMath.sub, KitMath.dot, KitMath.cross, KitMath.norm, KitMath.scale

-- A primitive's build(params, emit) calls emit:face(points, flat, normals). `flat` faces may be dropped as hidden.
-- `normals` (optional, one unit vector per point, kit-part space) shades the face round; omitted = the face's own.
function KM.emitter()
    local e = { faces = {} }
    function e:face(pts, flat, normals)
        self.faces[#self.faces + 1] = { pts = pts, flat = flat and true or false, normals = normals }
    end
    return e
end

-- Newell normal (works for any planar polygon, either winding).
function KM.normal(pts)
    local n = V(0, 0, 0)
    for i = 1, #pts do
        local a, b = pts[i], pts[i % #pts + 1]
        n.x = n.x + (a.y - b.y) * (a.z + b.z)
        n.y = n.y + (a.z - b.z) * (a.x + b.x)
        n.z = n.z + (a.x - b.x) * (a.y + b.y)
    end
    return norm(n)
end

-- Reverse `pts` in place when its normal points toward `center` (convex primitives only).
function KM.orient(pts, center)
    local c = V(0, 0, 0)
    for _, p in ipairs(pts) do c = add(c, p) end
    c = scale(c, 1 / #pts)
    if dot(KM.normal(pts), sub(c, center)) < 0 then
        for i = 1, math.floor(#pts / 2) do pts[i], pts[#pts + 1 - i] = pts[#pts + 1 - i], pts[i] end
    end
    return pts
end

local EPS = 1e-5
local function inside(p, g)   -- p within convex polygon g (counter-clockwise about g.n), or on its edge
    for i = 1, #g.pts do
        local a, b = g.pts[i], g.pts[i % #g.pts + 1]
        if dot(cross(sub(b, a), sub(p, a)), g.n) < -EPS then return false end
    end
    return true
end
-- shortcut: a face covered jointly by two parts is kept; upgrade if kits show many hidden faces.
local function covered(f, faces)
    for _, g in ipairs(faces) do
        if g.owner ~= f.owner and g.node == f.node and g.flat and dot(f.n, g.n) < -0.9999 and math.abs(dot(g.n, sub(f.pts[1], g.pts[1]))) < EPS then
            local all = true
            for _, p in ipairs(f.pts) do if not inside(p, g) then all = false break end end
            if all then return true end
        end
    end
    return false
end

local function wobble(p, w)
    if w <= 0 then return p end
    local qx, qy, qz = math.floor(p.x * 1000 + 0.5), math.floor(p.y * 1000 + 0.5), math.floor(p.z * 1000 + 0.5)
    return V(p.x + (KitMath.hash3(qx, qy, qz) - 0.5) * 2 * w,
             p.y + (KitMath.hash3(qy, qz, qx) - 0.5) * 2 * w,
             p.z + (KitMath.hash3(qz, qx, qy) - 0.5) * 2 * w)
end

local function uv(p, n, s)
    local ax, ay, az = math.abs(n.x), math.abs(n.y), math.abs(n.z)
    if ax >= ay and ax >= az then return p.z * s, -p.y * s end
    if ay >= az then return p.x * s, p.z * s end
    return p.x * s, -p.y * s
end

-- instances: { primitive, params, transform, material }. opts: density(material_id) -> px/m (default 256),
-- keep_hidden (bool). Returns { surfaces = { { material, positions, normals, uvs } sorted by material },
-- triangles, faces, hidden, bounds = { [instance index] = { min = {x,y,z}, max = {x,y,z} } } }. Bounds take every
-- EMITTED face (a part whose faces are all hidden keeps its box) at pre-wobble positions (wobble may poke past by
-- its amount).
function KM.build(instances, opts)
    opts = opts or {}
    local faces, bounds = {}, {}
    for idx, inst in ipairs(instances) do
        local e = KM.emitter()
        KitBash.primitive(inst.primitive).build(inst.params, e)
        for _, f in ipairs(e.faces) do
            local pts = {}
            for i, p in ipairs(f.pts) do
                local q = KitMath.xform(inst.transform, p)
                pts[i] = q
                local b = bounds[idx]
                if not b then bounds[idx] = { min = V(q.x, q.y, q.z), max = V(q.x, q.y, q.z) }
                else
                    b.min.x, b.min.y, b.min.z = math.min(b.min.x, q.x), math.min(b.min.y, q.y), math.min(b.min.z, q.z)
                    b.max.x, b.max.y, b.max.z = math.max(b.max.x, q.x), math.max(b.max.y, q.y), math.max(b.max.z, q.z)
                end
            end
            local vn
            if f.normals then   -- the part's basis is a pure rotation: turn each normal with it
                vn = {}
                for i, n in ipairs(f.normals) do vn[i] = sub(KitMath.xform(inst.transform, n), inst.transform.origin) end
            end
            faces[#faces + 1] = { pts = pts, n = KM.normal(pts), flat = f.flat, owner = idx, vn = vn,
                                  material = inst.material, wobble = inst.params.wobble or 0,
                                  node = inst.node and inst.node.name or nil }
        end
    end
    -- ⚑ A NODE (kitbash.lua expand_part) gets surfaces of its own (`node` = its name), and `nodes[name].pivot`.
    local by_mat, hidden, tris, nodes = {}, 0, 0, nil
    for _, inst in ipairs(instances) do
        if inst.node then
            nodes = nodes or {}
            local o = inst.node.pivot
            nodes[inst.node.name] = nodes[inst.node.name] or { pivot = { x = o.x, y = o.y, z = o.z } }
        end
    end
    for _, f in ipairs(faces) do
        if not opts.keep_hidden and f.flat and covered(f, faces) then
            hidden = hidden + 1
        else
            local mk = f.node and (f.node .. '\0' .. f.material) or f.material
            local s = by_mat[mk]
            if not s then s = { material = f.material, node = f.node, positions = {}, normals = {}, uvs = {} } by_mat[mk] = s end
            local density = opts.density and opts.density(f.material) or 256
            local k = density / KM.LAYER_PX
            local w = {}
            for i, p in ipairs(f.pts) do w[i] = wobble(p, f.wobble) end
            for i = 2, #f.pts - 1 do
                local tri = { 1, i, i + 1 }
                local tn = norm(cross(sub(w[tri[2]], w[tri[1]]), sub(w[tri[3]], w[tri[1]])))
                for _, j in ipairs(tri) do
                    local P, n = s.positions, #s.positions
                    P[n + 1], P[n + 2], P[n + 3] = w[j].x, w[j].y, w[j].z
                    local N, m, vn = s.normals, #s.normals, f.vn and f.vn[j] or tn
                    N[m + 1], N[m + 2], N[m + 3] = vn.x, vn.y, vn.z
                    local u, v = uv(f.pts[j], f.n, k)
                    local q = #s.uvs
                    s.uvs[q + 1], s.uvs[q + 2] = u, v
                end
                tris = tris + 1
            end
        end
    end
    local surfaces, ids = {}, {}
    for id in pairs(by_mat) do ids[#ids + 1] = id end
    table.sort(ids)
    for _, id in ipairs(ids) do surfaces[#surfaces + 1] = by_mat[id] end
    return { surfaces = surfaces, triangles = tris, faces = #faces, hidden = hidden, bounds = bounds, nodes = nodes }
end

return KM
