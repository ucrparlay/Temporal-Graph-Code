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

# Set the different idx_size values we are interested in
#idx_size_values = [1000, 10000, 100000, 1000000, 10000000, 100000000]
idx_size_values = [1000000, 10000000]

is_x_set = False
for _, idx_size in enumerate(idx_size_values):
    print('idx_size:', idx_size)
    idx_size_label = numerize.numerize(idx_size)

    filtered_data = data[(data['idx_size']) == idx_size]

    if not is_x_set:
        # Use the leaf size values as the x coordinates
        x = filtered_data['elems_per_leaf']
        xvals = range(len(x))
        print('x: ', x)
        ax.set_xticks(xvals)
        xticks = [str(xlabel) for xlabel in x]
        print('xticks: ', xticks)
        ax.set_xticklabels(xticks)
        ax.set_xlabel('Leaf size (#elements)')
        is_x_set = True

    # Use the runtime values as the y coordinates
    y = filtered_data['runtime']
    print('y: ', y)

    ax.plot(xvals, y, label=idx_size_label)

ax.set_ylabel('Runtime (seconds)')
ax.legend(loc='best')

# y axis linear scale
ax.set_ylim(0, np.max(y) * 1.2)

# y axis log scale
#ax.set_yscale('log')
#ax.set_ylim(0.00001, np.max(y) * 10)

# Save the figure as a PDF file
f = 'leafsize_vs_buildtime.pdf'
plt.savefig(f, bbox_inches='tight')
print('saved as ', f)
