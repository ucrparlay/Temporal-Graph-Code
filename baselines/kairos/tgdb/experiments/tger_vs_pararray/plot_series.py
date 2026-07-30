import argparse
from numerize import numerize
import matplotlib.pyplot as plt
import pandas as pd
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


def plot(normalize=False):

    # one plot for each size (e.g., 10K elements, 100M elements, etc)
    for dim in ['BST', 'heap']:
        print('Reading dataframes...')

        window_label = None
        df_TGER = None
        df_ParArray = None

        # Currently we only have "Most Recent" for BST.
        if dim == 'BST':
            window_label = 'most recent'
            window_code = 'MR'
            df_TGER = pd.read_csv('csv/TGER-query_varying_' + dim + '-' +
                                  window_code + '.csv')
            df_ParArray = pd.read_csv('csv/ParArray-query_varying_' + dim +
                                      '-' + window_code + '.csv')

        # Currently we only have "Least Recent" for heap.
        if dim == 'heap':
            window_label = 'least recent'
            window_code = 'LR'
            df_TGER = pd.read_csv('csv/TGER-query_varying_' + dim + '-' +
                                  window_code + '.csv')
            df_ParArray = pd.read_csv('csv/ParArray-query_varying_' + dim +
                                      '-' + window_code + '.csv')

        print(df_TGER.head())
        print(df_ParArray.head())
        print('done.')

        for n_elements in df_TGER['n_elements'].unique():
            n_label = numerize.numerize(int(n_elements))
            print('Plotting for dim=' + dim + ' and n_elements=' + n_label +
                  '...')

            # window_size is X axis
            x1 = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]
            x = ['%2.1f' % v for v in x1]
            xvals = range(len(x))

            fig, ax = plt.subplots(figsize=(4.5, 2), dpi=100)
            ax.set_prop_cycle(monochrome)
            ax.set_title(n_label + ' edges')
#            ax.set_title(n_label + ' elements, querying over ' + dim +
#                         ' dimension')  #, pad=5)
            ax.set_xlabel('Query window size (% of ' + window_label +
                          ' edges)')

            if normalize:
                ax.set_ylabel('Norm. Avg. Runtime')
                ax.set_yticks(np.arange(0, 1.1, 0.25))
                ax.set_ylim([0, 1.1])
            else:
                ax.set_ylabel('Runtime (secs)')

            y_TGER = df_TGER.loc[(
                df_TGER['n_elements'] == n_elements)]['runtime_secs']
            y_ParArray = df_ParArray.loc[(
                df_ParArray['n_elements'] == n_elements)]['runtime_secs']

            if normalize:
                ax.plot(xvals, y_TGER / y_ParArray, label='TGER')
                ax.plot(xvals,
                        y_ParArray / y_ParArray,
                        label='T-CSR')
            else:
                ax.plot(xvals, y_TGER, label='TGER')  #, fillstyle='none')
                ax.plot(xvals, y_ParArray,
                        label='T-CSR')  #, fillstyle='none')

            # set x ticks
            ax.set_xticks(xvals)
            xlabels = [str(xlabel) + '%' for xlabel in x]
            xlabels = [x.replace('.0', '') for x in xlabels]
            ax.set_xticklabels(xlabels)

            # prevent scientific notation on Y axis
            #ax.yaxis.set_major_formatter(ticker.ScalarFormatter())
            #ax.yaxis.set_minor_formatter(ticker.ScalarFormatter())
            #ax.ticklabel_format(style='plain', useOffset=False, axis='y')
            ax.legend(loc='lower right')

            #ax.legend(loc='upper left', bbox_to_anchor=(-0.015, 1.21), ncol=2, fancybox=True, shadow=True)

            #plt.tight_layout()
            #plt.plot()
            #plt.show()

            # PDF file.
            out = 'series_TGER_vs_ParArray-' + dim + '-' + window_code + '-' + n_label + '_query.pdf'
            if normalize:
                out = 'normalized-' + out

            print('saving plot as ', out)
            plt.savefig(out, format='pdf', bbox_inches='tight')


if __name__ == "__main__":
    parser = argparse.ArgumentParser(
        description='Plots for TGER vs ParArray microbench.')
    parser.add_argument(
        '-n',
        '--normalize',
        help='Normalizes TGER results using ParArray as baseline.',
        dest='normalize',
        action='store_true')
    parser.set_defaults(normalize=False)

    args = parser.parse_args()
    plot(**vars(args))
