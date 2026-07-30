import pandas as pd

# Dictionary of algorithms and their names in the table
app_mapping = {
    'E. Arrival': 'temporalpath-earliestarrival',
    'T. BFS': 'temporalbfs',
    'T. CC': 'temporalcomponents',
    'T. k-core': 'temporalkcore',
    'T. PageRank': 'temporalpagerank',
    'Fastest': 'temporalpath-fastest',
    'L. Departure': 'temporalpath-latestdeparture',
    'S. Duration': 'temporalpath-shortest',
    'T. BC': 'temporalbc-fastest'
}

# Same as above, but with the names as strings
app_keys = [
    'E. Arrival', 'L. Departure', 'Fastest', 'S. Duration', 'T. BFS', 'T. CC',
    'T. k-core', 'T. BC', 'T. PageRank'
]

dataset_keys = [
    'bitcoin', 'copresence', 'netflow', 'reddit-reply', 'sx-stackoverflow',
    'transportation', 'twitter-cache', '500Medges', '1Bedges'
]

# Read the table
df = pd.read_csv('data.csv')
print(df.head())

# Print the table
for k in app_keys:
    print(k)
    for d in dataset_keys:
        w1 = df[(df['dataset'] == d) & (df['app'] == app_mapping[k])]['w1']
        w24 = df[(df['dataset'] == d) & (df['app'] == app_mapping[k])]['w24']
        print(f"w1={w1}")
        print(f"w24={w24}")
        print(f"& %{d}")
    print("\\\\")
