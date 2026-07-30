import argparse
import matplotlib.pyplot as plt
import pandas as pd
import numpy as np
import scipy as sp
import seaborn as sns
# Seaborn global settings.
sns.set(
    context='paper',
#    font='serif',
#    font_scale=2,
    rc={
        'lines.linewidth': 3,
        'lines.markeredgewidth': 1,
        'lines.markersize': 12
    })
sns.set_style(
    'white', {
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


def plot(input_csv, out_pdf):
  bar_cycle = (cycler('zorder', [10]) * cycler('edgecolor', 'k') *
               # need to be the same size for "plus" operation
               (cycler('color', ['dimgrey', 'darkgray', 'lightgrey', 'white']) +
                cycler('hatch', ['///', '...','\///', 'xxx']))
              )
  styles = bar_cycle()

  labels = ['BC', 'BFS', 'CC', 'E. Arrival', 'Fastest', 'PageRank', 'k-core']
  csr = [20, 34, 30, 35, 27, 25, 30]
  hybrid = [25, 32, 34, 20, 25, 22, 28]

  x = np.arange(len(labels))  # the label locations
  width = 0.35  # the width of the bars

  fig, ax = plt.subplots(figsize=(5.5, 3), dpi=100)
  rects1 = ax.bar(x - width/2, csr, width, **next(styles), label='CSR')
  rects2 = ax.bar(x + width/2, hybrid, width, **next(styles), label='Hybrid')

  # Add some text for labels, title and custom x-axis tick labels, etc.
  ax.set_ylabel('Running time (seconds)')
  ax.set_xticks(x)
  ax.set_xticklabels(labels)

  #ax.bar_label(rects1, padding=3)
  #ax.bar_label(rects2, padding=3)

  plt.legend() #loc=2)
  plt.tight_layout()
  plt.show()

  fig.savefig(out_pdf, format='pdf', bbox_inches='tight')
  print(f'Saved plot as {out_pdf}.')


if __name__ == "__main__":
  parser = argparse.ArgumentParser(description='Plots experiment results.')
  parser.add_argument(
      '-i',
      '--input_csv',
      help='Relative path of input results CSV.',
      required=True)
  parser.add_argument(
      '-o',
      '--out_pdf',
      help='Relative path of output PDF plot.',
      required=True)

  args = parser.parse_args()

  plot(**vars(args))
