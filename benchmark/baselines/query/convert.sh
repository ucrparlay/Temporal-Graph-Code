python3 - <<'PY'
src = "graph500-23.txt"
dst = "graph500-23.data"

edges = []
verts = set()
times = set()

print("Reading...")
with open(src) as f:
    for i, line in enumerate(f):
        if not line.strip() or line.startswith("#"):
            continue
        u, v, t = map(int, line.split()[:3])
        edges.append((u, v, t))
        verts.add(u)
        verts.add(v)
        times.add(t)

print("Building mappings...")
vmap = {v: i for i, v in enumerate(sorted(verts))}
tmap = {t: i for i, t in enumerate(sorted(times))}

print("Writing...")
with open(dst, "w") as f:
    f.write(f"{len(tmap)} {len(vmap)} {len(edges)}\n")
    for u, v, t in edges:
        f.write(f"{vmap[u]} {vmap[v]} {tmap[t]}\n")

print("done")
print("num_time =", len(tmap))
print("num_vert =", len(vmap))
print("num_edge =", len(edges))
print("output   =", dst)
PY