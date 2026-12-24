# Makes the performance charts in docs/images (run: python make-charts.py; needs matplotlib).
# Numbers come from docs/PERFORMANCE.md and the overnight-1.19.23 / overnight-1.19.24 /
# desktop-overnight-1.19.23 / overnight-1.19.24-desktop READMEs.
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import Patch
plt.rcParams['svg.fonttype']='none'
plt.rcParams['font.family']=['DejaVu Sans']

themes={
 'light':dict(bg='#ffffff',text='#191919',text2='#666666',grid='#e6e6e6',base='#9c9c9c',s1='#257de0',s2='#f47230'),
 'dark': dict(bg='#0d1117',text='#efefef',text2='#9c9c9c',grid='#30363d',base='#7a7a7a',s1='#338ced',s2='#e76624'),
}
# A: frame rate, game's own code vs X3Perf on two computers, each from the same matched A/B run
# with 1.19.23 (all features switched on and off every 210 s, matched by object count): laptop
# overnight-1.19.23, desktop desktop-overnight-1.19.23. The walk fallback (1.19.24) applied to each
# computer's X3Perf bars as the % change measured in its own fallback A/B (laptop overnight-1.19.24,
# desktop overnight-1.19.24-desktop; frame-weighted, calm bins and the 1,000s / 1,200s bins).
sit=['Calm flight\n(under 500 objects)','Big battle\n(1,000+ objects)','Very big battle\n(1,200+ objects)']
fps=lambda l:[1000/m for m in l]
lap_stock=[12.65,21.58,23.01]; lap_x3=[10.02,20.49,21.86]
fb=[+0.002,-0.066,-0.087]
lap_fb=[m*(1+d) for m,d in zip(lap_x3,fb)]
desk_stock=[6.95,13.24,14.93]; desk_x3=[5.07,11.71,13.39]
desk_fbd=[+0.002,-0.042,-0.041]
desk_fb=[m*(1+d) for m,d in zip(desk_x3,desk_fbd)]
machines=[
 dict(name='Laptop',spec='Dell Latitude 7430: Core i7-1265U, 32 GB DDR4-3200,\nIntel Iris Xe graphics; game at 1600x900',
      bars=[fps(lap_stock),fps(lap_x3),fps(lap_fb)]),
 dict(name='Desktop',spec='Core i9-13900KS, 64 GB DDR5-6400,\nNVIDIA RTX 3090 Ti; game at 2560x1440',
      bars=[fps(desk_stock),fps(desk_x3),fps(desk_fb)]),
]
A=machines
# B: ms saved per frame by milestone, each from its own matched test
ms=['Cached scene walk +\nfast rotation maths\n(1.4 to 1.9.8)','Collision pair\nskipping\n(1.13 to 1.18.2)','Controller check\n(1.18.1)','D3DX lookup cache +\npreshader skip\n(1.19.10 to 1.19.15)','Walk fallback\nin battles\n(1.19.24)']
calm=[2.75,0.20,0.20,0.02,0.00]
battle=[-0.67,1.67,0.20,0.42,1.62]

def chartA(th,fn):
    t=themes[th]
    import numpy as np
    fig,axes=plt.subplots(1,2,figsize=(12,5.6),dpi=100,sharey=True)
    fig.patch.set_facecolor(t['bg'])
    labs=["Game's own code","X3Perf (1.19.23, measured)","X3Perf + walk fallback (1.19.24; from each computer's own A/B)"]
    x=np.arange(3); w=0.26
    for ax,m in zip(axes,machines):
        ax.set_facecolor(t['bg'])
        n=len(m['bars'])
        cols=[t['base'],t['s1'],t['s1']]
        for i in range(n):
            off=(i-(n-1)/2)*(w+0.02)
            bars=ax.bar(x+off,m['bars'][i],w,color=cols[i] if i<2 else t['bg'],edgecolor=t['s1'] if i==2 else cols[i],
                        linewidth=1.6 if i==2 else 0,hatch='////' if i==2 else None,zorder=3)
            for b,v in zip(bars,m['bars'][i]):
                ax.text(b.get_x()+b.get_width()/2,v+2,f'{v:.0f}',ha='center',va='bottom',fontsize=9.5,color=t['text'])
        for j in range(3):
            best=m['bars'][-1][j]; g=100*(best/m['bars'][0][j]-1)
            ax.text(x[j],max(m['bars'][0][j],best)+20,f'+{g:.0f}% fps',ha='center',fontsize=11,fontweight='bold',color=t['text'])
        ax.set_xticks(x); ax.set_xticklabels(sit,color=t['text'],fontsize=9.5)
        ax.set_ylim(0,245); ax.tick_params(axis='y',colors=t['text2'],labelsize=9); ax.tick_params(axis='x',length=0)
        ax.grid(axis='y',color=t['grid'],linewidth=0.8,zorder=0)
        for s_ in ax.spines.values(): s_.set_visible(False)
        ax.set_title(m['name'],loc='left',color=t['text'],fontsize=12,fontweight='bold',pad=34)
        ax.text(0,1.015,m['spec'],transform=ax.transAxes,color=t['text2'],fontsize=8.5,va='bottom')
    axes[0].set_ylabel('Frames per second (higher is better)',color=t['text2'],fontsize=10)
    hatch_patch=Patch(facecolor=t['bg'],edgecolor=t['s1'],hatch='////',label=labs[2])
    fig.legend(handles=[Patch(color=t['base'],label=labs[0]),Patch(color=t['s1'],label=labs[1]),hatch_patch],
               loc='upper left',bbox_to_anchor=(0.01,0.95),ncol=3,frameon=False,fontsize=9,labelcolor=t['text'])
    fig.suptitle('X3Perf frame rate vs the game\'s own code, on two computers',x=0.01,ha='left',y=0.985,color=t['text'],fontsize=13,fontweight='bold')
    fig.text(0.01,0.012,'X3TC 3.4 Steam, test save X01, Windows 11, the game\'s Automatic Quality Control off. Each computer: one matched A/B run with 1.19.23, all features switched\n'
             'on and off every 210 s, matched by object count (laptop overnight-1.19.23: 18 h, 112 battles; desktop: 13.8 h, 83 battles). Walk fallback: its measured change in each\n'
             'computer\'s own fallback A/B (laptop overnight-1.19.24: 67 h; desktop overnight-1.19.24-desktop: 16.3 h), applied to its X3Perf bars. Percentages: the last bar of each group vs the game.',
             color=t['text2'],fontsize=7.5,va='bottom')
    fig.tight_layout(rect=(0,0.085,1,0.93)); fig.savefig(fn,facecolor=t['bg'],dpi=200); plt.close(fig)

def chartB(th,fn):
    t=themes[th]
    import numpy as np
    fig,ax=plt.subplots(figsize=(9,4.8),dpi=100)
    fig.patch.set_facecolor(t['bg']); ax.set_facecolor(t['bg'])
    y=np.arange(len(ms))[::-1]; h=0.36
    b1=ax.barh(y+h/2+0.01,calm,h,color=t['s1'],label='Calm flight',zorder=3)
    b2=ax.barh(y-h/2-0.01,battle,h,color=t['s2'],label='Big battle (about 1,200 objects)',zorder=3)
    for bars,vals in ((b1,calm),(b2,battle)):
        for b,v in zip(bars,vals):
            txt='none' if v==0 else (f'{v:+.2f} ms cost' if v<0 else f'{v:.2f} ms')
            ax.text(max(v,0)+0.04,b.get_y()+b.get_height()/2,txt,va='center',fontsize=9,color=t['text'])
    ax.axvline(0,color=t['text2'],linewidth=0.8)
    ax.set_yticks(y); ax.set_yticklabels(ms,color=t['text'],fontsize=9)
    ax.set_xlabel('Frame time saved per frame, ms (more is better)',color=t['text2'],fontsize=10)
    ax.set_xlim(-0.8,3.2); ax.tick_params(axis='x',colors=t['text2'],labelsize=9); ax.tick_params(axis='y',length=0)
    ax.grid(axis='x',color=t['grid'],linewidth=0.8,zorder=0)
    for s in ax.spines.values(): s.set_visible(False)
    ax.legend(loc='lower left',bbox_to_anchor=(0,1.0),ncol=2,frameon=False,fontsize=9,labelcolor=t['text'])
    ax.set_title('What each milestone saved',loc='left',color=t['text'],fontsize=13,fontweight='bold',pad=30)
    fig.text(0.01,0.012,'Walk and collision: overnight-1.19.23 (one matched run; in big battles the cached walk cost more than the game\'s own).\n'
             'Others: each feature\'s own matched test (docs/PERFORMANCE.md). Tests ran at different times, so the bars are not exactly additive.',color=t['text2'],fontsize=7.5,va='bottom')
    fig.tight_layout(rect=(0,0.07,1,1)); fig.savefig(fn,facecolor=t['bg'],dpi=200); plt.close(fig)

for th in ('light','dark'):
    chartA(th,f'fps-{th}.svg'); chartA(th,f'fps-{th}.png')
    chartB(th,f'milestones-{th}.svg'); chartB(th,f'milestones-{th}.png')
print([[round(v,1) for v in row] for m in A for row in m['bars']])
