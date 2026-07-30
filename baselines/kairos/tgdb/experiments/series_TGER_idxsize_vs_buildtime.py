import pandas as pd
from numerize import numerize
import matplotlib.pyplot as plt
import numpy as np
import scipy as sp
import seaborn as sns
# Seaborn global settings.
sns.set(
    context='paper',
    #    font='serif',
    font_scale=1.2,
    rc={
        'lines.linewidth': 3,
        'lines.markeredgewidth': 1,
        'lines.markersize': 12,
        'xtick.major.pad': -2,
        'ytick.major.pad': -2
    })
sns.set_style(
    'white',
    {
        'axes.linewidth': 1.5,
        'axes.edgecolor': '.0',
        'axes.labelcolor': '.0',
        #        'font.family': 'serif',
        #        'font.serif': 'Times New Roman',
        'grid.color': '.0',
        'text.color': '.0',
        'xtick.color': '.0',
        'ytick.color': '.0'
    })
sns.despine(top=False, bottom=False)

from cycler import cycler
monochrome = (
    cycler('color', ['k']) *
    # need to be the same size for "plus" operation
    (cycler('linestyle', ['-', '--', ':', '-.']) +
     cycler('marker', ['o', '^', 'x', 's'])))

print('plotting...')
fig = plt.figure(figsize=(5.5, 2.5), dpi=200)
ax = plt.gca()
ax.set_prop_cycle(monochrome)
ax.set_xlabel('Leaf size')
ax.set_ylabel('Build time (s)')

# Read the CSV file
f = 'vtune/csv-intel_sdp-microbench/TGER_build_simplified.csv'
data = pd.read_csv(f)

# Set the different leaf_size values we are interested in
leaf_size_values = [1, 64, 4096]

is_x_set = False
for _, leaf_size in enumerate(leaf_size_values):
    print('leaf_size:', leaf_size)

    filtered_data = data[(data['elems_per_leaf']) == leaf_size]

    if not is_x_set:
        # idx_size is x coordinate
        x = filtered_data['idx_size']
        #x = filtered_data['idx_size'][:-1]  # take out 100M
        xvals = range(len(x))
        print('x: ', x)
        ax.set_xticks(xvals)

        xticks = [numerize.numerize(xlabel) for xlabel in x]
        print('xticks: ', xticks)
        ax.set_xticklabels(xticks)
        ax.set_xlabel('Index size (#elements)')
        is_x_set = True

    # Use the runtime values as the y coordinates
    y = filtered_data['runtime']
    #    y = filtered_data['runtime'][:-1]  # take out 100M
    print('y: ', y)

    ax.plot(xvals, y, label=leaf_size)

ax.set_ylabel('Runtime (seconds)')
ax.legend(title='leaf size', loc='best')

# y axis linear scale
#ax.set_ylim(0, np.max(y) * 1.2)

# y axis log scale
ax.set_yscale('log')
ax.set_ylim(0.00001, np.max(y) * 10)

# Save the figure as a PDF file
f = 'idxsize_vs_buildtime.pdf'
plt.savefig(f, bbox_inches='tight')
print('saved as ', f)
