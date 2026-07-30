# Timing.
import time

# Data manipulation.
import collections
import pandas as pd
import sys


def to_snap(filename):
  start_time = time.time()

  #n=1000
  #print(f'\nLoading first {n} rows from {filename} into Pandas dataframe...')
  print(f'Loading {filename} into Pandas dataframe...')
  df = pd.read_csv(filename,
                   names=['timestamp', 'obj_key', 'key_size', 'value_size', 'client_id', 'operation','TTL'])
                   #nrows=n)  # sample first n rows for faster prototyping
  print('Done.')

  print('\ndf.head():')
  print(df.head())

  # key as str -> key as monotonically increasing sequence
  print('\nMapping object hashes to monotonically increasing unique ids...')
  obj_ids = {k: v for v, k in enumerate(df['obj_key'].unique())}
  df['obj_key_int'] = df.apply(lambda x: obj_ids[x['obj_key']], axis=1)
  print('Done.')

  print('\nCreating temporal graph from trace...')

  # map operation type into "write" or "read":
  # get/gets -> "read"
  # add/append/cas/decr/delete/incr/prepend/replace/set -> "write"
  df2 = df[['obj_key_int', 'client_id', 'timestamp', 'operation']]
  df2_reads = df2.copy(deep=True)[df2['operation'].isin(['get', 'gets'])]
  df2_writes = df2.copy(deep=True)[df2['operation'].isin(['add', 'append', 'cas', 'decr', 'delete', 'incr', 'prepend', 'replace', 'set'])]

  # (client_id)-[writes_to]->(obj_key) edges
  df2_writes = df2_writes.rename(columns={'client_id': 'src', 'obj_key_int': 'dst'})[['src','dst','timestamp']]

  # (obj_key)-[is_read_by]->(client_id) edges
  df2_reads = df2_reads.rename(columns={'obj_key_int': 'src', 'client_id': 'dst'})[['src','dst','timestamp']]

  # all edges
  df2_edges = pd.concat([df2_writes, df2_reads], ignore_index=True)
  print('Done.')

  # Optional: retrieve interarrival times to get a sense of the distribution.
  #
  # # sort by tstamp: needed for inter-arrival times
  # df2_edges.sort_values(by='timestamp', inplace=True)
  #
  # # aggr stat as default event duration
  # iat_max = df2_edges['timestamp'].diff().max()
  # iat_min = df2_edges['timestamp'].diff().min()
  # iat_mean = df2_edges['timestamp'].diff().mean()
  # print(f'interarrival times: max={iat_max}, min={iat_min}, mean={iat_mean}')

  #out = filename + '-first_' + str(n) + '_rows.snap'
  out = filename + '.snap'

  df2_edges.to_csv(out, header=None, index=False, sep=' ')
  print(f'\nSaved as "{out}".')

  end_time = time.time()
  print(f'\nTotal runtime: {end_time - start_time}')


# main()
if __name__ == "__main__":
  if len(sys.argv) != 2:
    print(f'Usage: python {sys.argv[0]} <TWITTER_TRACE_FILENAME>')

  # e.g., filename '/data/tgdb/temporal_nets/twitter-cache/cluster1.6'
  to_snap(sys.argv[1])
