import argparse
import itertools
import matplotlib.pyplot as plt
import matplotlib.patches as mpatches  # for manual legend
import numpy as np
import os
import pandas as pd
import seaborn as sns
import sys

# Seaborn global settings.
sns.set(
    context='paper',
    font='serif',
    font_scale=2,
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
        'font.family': 'serif',
        'font.serif': 'Times New Roman',
        'grid.color': '.0',
        'text.color': '.0',
        'xtick.color': '.0',
        'ytick.color': '.0'
    })
sns.despine(top=False, bottom=False)


def plot(input_csv, out_pdf, x_axis_column, y_axis_column, x_axis_label,
         y_axis_label, hue_column, multi_color, y_min, y_max, x_min, x_max,
         error_bars, rotate_xlabels, hide_xlabels, log_scale_y, log_scale_x,
         legend_ncol, legend_bbox_left, legend_bbox_up, markers,
         show_all_xticks, show_all_yticks, fig_width, fig_height, title):
    print(f'\nparsing {input_csv}')

    df = pd.read_csv(input_csv)

    plt.figure()

    if title:
        plt.title(title)

    kwargs = {
        'data': df,
        'x': x_axis_column,
        'y': y_axis_column,
    }

    ax = None
    palette = sns.color_palette('colorblind', 8)
    labels = None
    handles = []

    if hue_column is not None:
        labels = df[hue_column].unique().tolist()
        kwargs['hue'] = hue_column
        kwargs['palette'] = palette
    elif multi_color:
        labels = df[x_axis_column].unique().tolist()
        kwargs['palette'] = palette
        it = itertools.cycle(palette)
        for label in labels:
            handles.append(
                mpatches.Patch(
                    facecolor=next(it), label=label, edgecolor='black'))
    else:
        kwargs['color'] = '#0174B0'  # blue

    if not error_bars:
        kwargs['ci'] = None
    else:
        kwargs['errwidth'] = 2

    # series factorplot
    kwargs['kind'] = 'point'
    kwargs['capsize'] = 0.2
    print(f'markers={markers}')
    kwargs['markers'] = markers or [
        'o', 'v', '^', 'x', 's', '*', '+', 'h', 'd'
    ]
    kwargs['scale'] = 0.5
    kwargs['legend'] = False  # we add it manually later

    m = iter(kwargs['markers'])
    for n, data in df.groupby(hue_column):
        # Highlight "special" series.
        if n == "$|E|$":
            plt.plot(
                data[x_axis_column],
                data[y_axis_column],
                '--',
                marker=next(m),
                label=n)
        else:
            plt.plot(
                data[x_axis_column],
                data[y_axis_column],
                marker=next(m),
                label=n)

    ax = plt.gca()
    ax.set(xlabel=x_axis_label)

    if y_axis_label:
        ax.set(ylabel=y_axis_label)
    else:
        ax.set(ylabel='')

    # Axis's scales and limits.
    if log_scale_y:
        if not y_min:
            ax.set_yscale('symlog')
        else:
            ax.set_yscale('log')
    if log_scale_x:
        if not x_min:
            ax.set_xscale('symlog')
        else:
            ax.set_xscale('log')
    ylim = (y_min or 0.0, y_max or df[y_axis_column].max() * 1.01)
    xlim = (x_min or 0.0, x_max or df[x_axis_column].max() * 1.01)
    ax.set(ylim=ylim, xlim=xlim)

    legend_kwargs = {
        'borderpad': 0.2,
        'borderaxespad': 0.0,
        'columnspacing': 1.0,
        'handletextpad': 0.2,
        'loc': 'upper left',
        'ncol': legend_ncol or 1,
        'labelspacing': 0.3,
        'bbox_to_anchor': (legend_bbox_left or 0.0, legend_bbox_up or 1.0),
        'frameon': True,
        'shadow': True
    }
    if hue_column is None and multi_color:
        plt.legend(handles=handles, labels=labels, **legend_kwargs)
    else:
        plt.legend(**legend_kwargs)

    # Supress scientific notation.


#    plt.ticklabel_format(style='plain', axis='y')

    if rotate_xlabels:
        for bar in ax.get_xticklabels():
            bar.set_rotation(-45)

    if hide_xlabels:
        ax.set(xticklabels=[])

    if show_all_xticks:
        plt.xticks(df[x_axis_column])

    if show_all_yticks:
        plt.yticks(df[y_axis_column])

    fig = plt.gcf()  # ax.get_figure()

    fig.set_size_inches(fig_width, fig_height)
    fig.savefig(out_pdf, format='pdf', bbox_inches='tight')

    print(f'Saved plot as {out_pdf}')

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description='Plots experiment results.')
    parser.add_argument(
        '-i',
        '--input_csv',
        help='Relative path of input micro-bench results CSV.',
        required=True)
    parser.add_argument(
        '-o',
        '--out_pdf',
        help='Relative path of output PDF plot.',
        required=True)
    parser.add_argument(
        '-x',
        '--x_axis_column',
        help='Column name on pandas dataframe for X axis data.',
        required=True)
    parser.add_argument(
        '-xl', '--x_axis_label', help='Label for X axis.', required=True)
    parser.add_argument(
        '-y',
        '--y_axis_column',
        help='Column name on pandas dataframe for Y axis data.',
        required=True)
    parser.add_argument('-yl', '--y_axis_label', help='Label for Y axis.')
    parser.add_argument(
        '--hue_column',
        help='Column name on pandas dataframe for hue.',
        required=False)
    parser.add_argument('--y_min', help='Min value on Y axis', type=float)
    parser.add_argument('--y_max', help='Max value on Y axis', type=float)
    parser.add_argument('--x_min', help='Min value on X axis', type=float)
    parser.add_argument('--x_max', help='Max value on X axis', type=float)
    parser.add_argument(
        '--error_bars',
        help='Enable error bars on bar plot (default).',
        dest='error_bars',
        action='store_true')
    parser.add_argument(
        '--no-error_bars',
        help='Disable error bars on bar plot.',
        dest='error_bars',
        action='store_false')
    parser.set_defaults(error_bars=True)
    parser.add_argument(
        '--rotate_xlabels', dest='rotate_xlabels', action='store_true')
    parser.add_argument(
        '--no-rotate_xlabels', dest='rotate_xlabels', action='store_false')
    parser.set_defaults(rotate_xlabels=False)
    parser.add_argument(
        '--hide_xlabels', dest='hide_xlabels', action='store_true')
    parser.add_argument(
        '--no-hide_xlabels', dest='hide_xlabels', action='store_false')
    parser.set_defaults(hide_xlabels=False)
    parser.add_argument(
        '--multi_color', dest='multi_color', action='store_true')
    parser.add_argument(
        '--no-multi_color', dest='multi_color', action='store_false')
    parser.set_defaults(multi_color=False)
    parser.add_argument(
        '--log_scale_y', dest='log_scale_y', action='store_true')
    parser.set_defaults(log_scale_y=False)
    parser.add_argument(
        '--log_scale_x', dest='log_scale_x', action='store_true')
    parser.set_defaults(log_scale_x=False)
    parser.add_argument('--legend_ncol', type=int)
    parser.add_argument('--legend_bbox_left', type=float)
    parser.add_argument('--legend_bbox_up', type=float)
    parser.add_argument('--markers', nargs='+')
    parser.add_argument(
        '--show_all_xticks', dest='show_all_xticks', action='store_true')
    parser.set_defaults(show_all_xticks=False)
    parser.add_argument(
        '--show_all_yticks', dest='show_all_yticks', action='store_true')
    parser.set_defaults(show_all_yticks=False)
    parser.add_argument('--fig_width', type=float)
    parser.set_defaults(fig_width=4)
    parser.add_argument('--fig_height', type=float)
    parser.set_defaults(fig_height=4)
    parser.add_argument('--title')

    args = parser.parse_args()

    plot(**vars(args))
