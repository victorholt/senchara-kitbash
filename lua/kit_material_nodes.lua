-- kit_material_nodes.lua -- core's built-in kit material nodes. They run in C++ (KitTextureGraph); these are their
-- schemas. All are tileable. Gray nodes write the same value to R, G and B.
return function(M)
    M.register_node('core:noise', { builtin = true, inputs = 0, doc = 'Tileable value noise, octaves summed.',
        params = { scale = { type = 'vec2', min = 1, max = 256, default = { 4, 4 }, doc = 'cells across the tile (whole numbers)' },
                   octaves = { type = 'int', min = 1, max = 8, default = 4 }, persistence = { type = 'number', min = 0, max = 1, default = 0.5 },
                   seed = { type = 'int', min = 0, max = 2147483647, default = 0 } } })
    M.register_node('core:planks', { builtin = true, inputs = 0, doc = 'Boards: 0 in the gaps, a per-board tone elsewhere.',
        params = { rows = { type = 'int', min = 1, max = 64, default = 4 }, segments = { type = 'int', min = 1, max = 16, default = 2 },
                   gap = { type = 'number', min = 0, max = 0.45, default = 0.04, doc = 'fraction of a row' },
                   stagger = { type = 'number', min = 0, max = 1, default = 0.5 }, variation = { type = 'number', min = 0, max = 1, default = 0.25 },
                   seed = { type = 'int', min = 0, max = 2147483647, default = 0 } } })
    M.register_node('core:cells', { builtin = true, inputs = 0, doc = 'Voronoi cells: crystal facets, flagstones, scales.',
        params = { scale = { type = 'vec2', min = 1, max = 64, default = { 4, 4 }, doc = 'cells across the tile (whole numbers)' },
                   jitter = { type = 'number', min = 0, max = 1, default = 1, doc = '0 = a square grid' },
                   output = { type = 'enum', values = { 'cell', 'facet', 'edge' }, default = 'cell',
                              doc = 'cell: a tone per cell; facet: the tone plus a per-cell slope; edge: 0 on the border' },
                   width = { type = 'number', min = 0.001, max = 1, default = 0.08, doc = 'edge: falloff, in cells' },
                   slope = { type = 'number', min = 0, max = 4, default = 0.6, doc = 'facet: tone change per cell' },
                   seed = { type = 'int', min = 0, max = 2147483647, default = 0 } } })
    M.register_node('core:color_ramp', { builtin = true, inputs = 1, doc = 'Maps a gray input through evenly spaced colours.',
        params = { stops = { type = 'list', of = { type = 'color' }, min_items = 2, max_items = 8 } } })
    M.register_node('core:blend', { builtin = true, inputs = 2, doc = 'Combines input 1 (base) with input 2.',
        params = { mode = { type = 'enum', values = { 'multiply', 'mix', 'add', 'screen' }, default = 'multiply' },
                   amount = { type = 'number', min = 0, max = 1, default = 1 } } })
    M.register_node('core:edge_wear', { builtin = true, inputs = 1, doc = 'Darkens a mask near its edges (worn board edges).',
        params = { width = { type = 'int', min = 1, max = 32, default = 4, doc = 'pixels' },
                   amount = { type = 'number', min = 0, max = 1, default = 0.5 } } })
end
