import bz2
import csv
import collections
import glob
import sys
import time


skip_duplicates = False

def to_snap(directory, out_snap):
  t0 = time.time()

  # Early-break for debugging.
  count = 0
  max_count = 3

  # Stop processing if we reach at least this many edges.
  max_edges = 600000000  # 600 million edges

  # set of unique vertex ids
  ids = set()

  # set of unique edges
  edges = set()

  last_file = None
  total_lines = 0
  lines = []
  last = 0
  for filename in sorted(glob.glob(directory + '/netflow*bz2')):
    print(f'-> Reading file {filename}...')
    with open(filename, 'rb') as fi:
      last_file=filename
      decomp = bz2.BZ2Decompressor()
      residue = b''

      for data in iter(lambda: fi.read(1 * 1024 * 1024), b''):
        # Read data block with residual of previous block as prefix.
        raw = residue + decomp.decompress(data)
        residue = b''

        current_block = raw.split(b'\n')
        if len(raw) > 0 and raw[-1] != b'\n':
            residue = current_block.pop()  # last line could be incomplete

        # Process current data block.
        process(current_block, lines, ids, edges)

        if (len(lines) - last) > 250000:
          #t1 = time.time()
          #print(f'Done: processed {len(lines) - last} lines in {t1-t0} secs.\n')
          print(f'{len(lines)} edges processed so far: {len(lines)}')
          last = len(lines)

        # Inner loop early-break for debugging.
        #count += 1
        #if count >= max_count:
        #  break

        # Inner loop early-break if we reach max number of edges to process.
        if len(lines) > max_edges:
          break

      # Finish processing last line.
      #process(residue, lines, ids, edges)

    # Outer loop early-break for debugging.
    #if count >= max_count:
    #  break

    # Outer loop early-break if we reach max number of edges to process.
    if len(lines) > max_edges:
      print('Reached max number of unique edges to process.')
      break

  # Now we can dump the edges to snap format.
  lines_to_snap(filename, lines, ids, out_snap)

  # Processing throughput.
  t = time.time() - t0
  print(f'Last file processed: {last_file}')
  print(f'Total throughput: {len(lines) / t} lines/sec')
  print(f'Total lines: {len(lines)}')
  print(f'Total runtime: {t}')


def process(block, lines, ids, edges):
  t0 = time.time()

  for line in block:
    # Time,Duration,SrcDevice,DstDevice,Protocol,SrcPort,DstPort,SrcPackets,DstPackets,SrcBytes,DstBytes
    cols = line.decode('utf-8').split(',')
    if len(cols) < 11:
      print('malformed line, skipping...')
      continue

    # skip self-loops
    if cols[2] == cols[3]:
      continue

    # skip flows where src didn't send anything
    if cols[7] == 0:
      continue

    srcdevice = cols[2].replace('Comp', '')
    dstdevice = cols[3].replace('Comp', '')
    srcport = cols[5].replace('Port', '')
    dstport = cols[6].replace('Port', '')

    if skip_duplicates:
      # V1: goes faster as it has less duplicate edges, but has way too many vertices
      #src = srcdevice + ':' + srcport  # src: truncated SrcDevice + SrcPort
      #dst = dstdevice + ':' + dstport  # dst: truncated DstDevice + DstPort

      # V2: goes slower than V1 due to too many duplicate edges, but has less vertices
      #src = srcdevice  # SrcService
      #dst = dstdevice  # DstService

      # V3: somewhere between V1 and V2 in terms of duplicate edges and number of vertices
      if len(srcdevice) >= 3:
        srcdevice = srcdevice[:-2]
      if len(dstdevice) >= 3:
        dstdevice = dstdevice[:-2]
      if len(srcport) >= 3:
        srcport = srcport[:-3]
      if len(dstport) >= 3:
        dstport = dstport[:-3]

    src = srcdevice + ':' + srcport
    dst = dstdevice + ':' + dstport

    edge = src + '-' + dst
    if skip_duplicates and edge in edges:
      continue
    elif skip_duplicates:
      edges.add(edge)

    ids.add(src)
    ids.add(dst)
    lines.append([
      src,
      dst,
      #int(cols[7]),  # weight: total number of packets
      1,  # unit weight
      int(cols[0]),  # start_time
      int(cols[0]) + int(cols[1])  # end_time
    ])


def lines_to_snap(filename, lines, ids, out_snap):
  # key as str -> key as monotonically increasing sequence
  print('\nMapping str to monotonically increasing unique ids...')
  obj_ids = {k: v for v, k in enumerate(ids)}
  print('Done.')

  # Can parallelize if too slow.
  print('\nUpdating ids...')
  for e in lines:
    src_id = obj_ids[e[0]]
    dst_id = obj_ids[e[1]]
    e[0] = src_id
    e[1] = dst_id
  print('Done.')

  print(f'\nWriting out as {out_snap}...')
  with open(out_snap, 'w') as f:
    writer = csv.writer(f, delimiter=' ')
    writer.writerows(lines)
  print(f'\nDone.')

  # Total mem consumption.
  #import os, psutil;
  #print(f'\nTotal mem: {psutil.Process(os.getpid()).memory_info().rss / 1024 ** 2}')

  print(f'\n|V|={len(ids)}, |E|={len(lines)}')

# main()
if __name__ == "__main__":
  if len(sys.argv) != 3:
    print(f'Usage: python {sys.argv[0]} <NETFLOW_BZ2_FILES_DIRECTORY> <OUT_FILE>')

  # e.g., directory '/data/tgdb/temporal_nets/netflow'
  to_snap(sys.argv[1], sys.argv[2])
