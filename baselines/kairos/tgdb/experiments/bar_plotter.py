import argparse
import itertools
import math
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
    font_scale=2,  # 1.5 for plots in original submission
    rc={'lines.linewidth': 3})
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
         y_axis_label, hue_column, multi_color, error_bars, rotate_xlabels,
         hide_xlabels, log_scale_x, log_scale_y, y_min, y_max, pad_y,
         autolegend, legend_ncol, legend_bbox_left, legend_bbox_up,
         rotate_xticks, fig_width, fig_height, title):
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
    palette = sns.color_palette('Paired', 8)  # 'colorblind', 8)
    labels = None
    handles = []

    if hue_column is not None:
        kwargs['palette'] = palette
        labels = df[hue_column].unique().tolist()
        kwargs['hue'] = hue_column
    elif multi_color:
        kwargs['palette'] = palette
        labels = df[x_axis_column].unique().tolist()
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

    ax = sns.barplot(**kwargs)

    # Axis's scales and limits.
    if log_scale_y:
        if not y_min:
            ax.set_yscale('symlog')
        else:
            ax.set_yscale('log')
    ylim = (y_min or 0.0, y_max or df[y_axis_column].max() * 1.01)
    ax.set(ylim=ylim)

    if pad_y:
        max_y = df[y_axis_column].max()
        new_ymax = max_y * 1.20  # pad by 20%
        if log_scale_y:
            nearest_pow_10 = math.ceil(math.log10(max_y))
            new_ymax = 10**(nearest_pow_10 + 1)
        ax.set_ylim(ymax=(new_ymax))

    # Axis labels.
    ax.set(xlabel=x_axis_label)
    if y_axis_label:
        ax.set(ylabel=y_axis_label)
    else:
        ax.set(ylabel='')

    if rotate_xticks:
        ax.set_xticklabels(ax.get_xticklabels(), rotation=45)

    legend_kwargs = {
        'borderpad': 0.2,
        'borderaxespad': 0.0,
        'columnspacing': 1.0,
        'handletextpad': 0.2,
        'loc': 'upper left',
        'ncol': legend_ncol or 1,
        'shadow': True
        #        'labelspacing': 0
    }
    if autolegend:
        legend_kwargs['loc'] = 'best'
    else:
        left = legend_bbox_left or 0.0
        up = legend_bbox_up or 1.2
        legend_kwargs['bbox_to_anchor'] = (left, up)
        legend_kwargs['frameon'] = True

    if hue_column is None and multi_color:
        ax.legend(handles=handles, labels=labels, **legend_kwargs)
    else:
        ax.legend(**legend_kwargs)

    if rotate_xlabels:
        for bar in ax.get_xticklabels():
            bar.set_rotation(-45)

    if hide_xlabels:
        ax.set(xticklabels=[])

    fig = ax.get_figure()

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
    parser.add_argument(
        '--no-error_bars',
        help='Disable error bars on bar plot.',
        dest='error_bars',
        action='store_false')
    parser.set_defaults(error_bars=True)
    parser.add_argument(
        '--rotate_xlabels', dest='rotate_xlabels', action='store_true')
    parser.set_defaults(rotate_xlabels=False)
    parser.add_argument(
        '--hide_xlabels', dest='hide_xlabels', action='store_true')
    parser.set_defaults(hide_xlabels=False)
    parser.add_argument(
        '--multi_color', dest='multi_color', action='store_true')
    parser.set_defaults(multi_color=False)
    parser.add_argument(
        '--log_scale_y', dest='log_scale_y', action='store_true')
    parser.set_defaults(log_scale_y=False)
    parser.add_argument(
        '--log_scale_x', dest='log_scale_x', action='store_true')
    parser.set_defaults(log_scale_x=False)
    parser.add_argument('--pad_y', dest='pad_y', action='store_true')
    parser.set_defaults(pad_y=False)
    parser.add_argument('--autolegend', dest='autolegend', action='store_true')
    parser.set_defaults(autolegend=False)
    parser.add_argument('--legend_ncol', type=int)
    parser.add_argument('--legend_bbox_left', type=float)
    parser.add_argument('--legend_bbox_up', type=float)
    parser.add_argument(
        '--rotate_xticks', dest='rotate_xticks', action='store_true')
    parser.set_defaults(rotate_xticks=False)
    parser.add_argument('--fig_width', type=float)
    parser.set_defaults(fig_width=6.5)
    parser.add_argument('--fig_height', type=float)
    parser.set_defaults(fig_height=3.2)
    parser.add_argument('--title')

    args = parser.parse_args()

    plot(**vars(args))
