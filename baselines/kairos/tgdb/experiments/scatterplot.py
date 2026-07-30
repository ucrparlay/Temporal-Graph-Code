import pandas as pd
from numerize import numerize
import numpy as np
import matplotlib.pyplot as plt

# Read the CSV file
f = 'vtune/csv-intel_sdp-microbench/TGER_query_parallel_simplfied-varying_elemsperleaf-LR.csv'
data = pd.read_csv(f)

# Set the different idx_size values
idx_size_values = [10000, 100000, 1000000, 10000000, 100000000]

# Set the elems_per_leaf values
elems_per_leaf_values = [1, 4, 16, 64, 256, 1024, 4096]

# Create the grid of subplots
fig, axes = plt.subplots(len(idx_size_values),
                         len(elems_per_leaf_values),
                         figsize=(30, 20),
                         sharex=True)

for i, idx_size in enumerate(idx_size_values):
    max_y = 0
    for j, elems_per_leaf in enumerate(elems_per_leaf_values):
        filtered_data = data[(data['elems_per_leaf'] == elems_per_leaf)
                             & (data['idx_size'] == idx_size)]

        # Use the window_size values as the x coordinates
        x = filtered_data['window_size']

        # Use the runtime values as the y coordinates
        y = filtered_data['runtime']

        axes[i, j].plot(x, y, 'o')

        # Set axis labels and a title
        if i == len(idx_size_values) - 1:
            axes[i, j].set_xlabel('Window Size')
        if j == 0:
            axes[i, j].set_ylabel('Runtime (seconds)')
            idx_size_label = numerize.numerize(idx_size)
            axes[i, j].set_title(
                f'idx_size: {idx_size_label}, elems_per_leaf: {elems_per_leaf}'
            )
        else:
            axes[i, j].set_title(f'elems_per_leaf: {elems_per_leaf}')
            axes[i, j].set_yticklabels([])

        max_y = max(max_y, np.max(y))

    # Set the y-axis limits for each subplot in the same row
    for j in range(len(elems_per_leaf_values)):
        axes[i, j].set_ylim(0, max_y * 1.2)

# Adjust the spacing between subplots
plt.subplots_adjust(hspace=0.5, wspace=0.3)

# Save the figure as a PDF file
plt.savefig("runtime_vs_window_size.pdf", bbox_inches='tight')

# Show the plot
plt.show()
