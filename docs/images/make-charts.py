# Makes the performance charts in docs/images (run: python make-charts.py; needs matplotlib).
# Numbers come from docs/PERFORMANCE.md and the overnight-1.19.23 / overnight-1.19.24 READMEs.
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
# A: frame rate, matched measurements (overnight-1.19.23) + walk fallback (overnight-1.19.24, applied as its measured % change)
sit=['Calm flight\n(under 500 objects)','Big battle\n(1,000+ objects)','Very big battle\n(1,200+ objects)']
stock_ms=[12.65,21.58,23.01]; x3_ms=[10.02,20.49,21.86]
fb=[+0.002,-0.066,-0.087]
fb_ms=[m*(1+d) for m,d in zip(x3_ms,fb)]
fps=lambda l:[1000/m for m in l]
A=[fps(stock_ms),fps(x3_ms),fps(fb_ms)]
# B: ms saved per frame by milestone, each from its own matched test
ms=['Cached scene walk +\nfast rotation maths\n(1.4 to 1.9.8)','Collision pair\nskipping\n(1.13 to 1.18.2)','Controller check\n(1.18.1)','D3DX lookup cache +\npreshader skip\n(1.19.10 to 1.19.15)','Walk fallback\nin battles\n(1.19.24)']
calm=[2.75,0.20,0.20,0.02,0.00]
battle=[-0.67,1.67,0.20,0.42,1.62]

def chartA(th,fn):
    t=themes[th]
    fig,ax=plt.subplots(figsize=(9,4.6),dpi=100)
    fig.patch.set_facecolor(t['bg']); ax.set_facecolor(t['bg'])
    import numpy as np
    x=np.arange(3); w=0.26
    cols=[t['base'],t['s1'],t['s1']]
    labs=["Game's own code","X3Perf (1.19.23, measured)","X3Perf + walk fallback (1.19.24; from its own A/B)"]
    for i in range(3):
        bars=ax.bar(x+(i-1)*(w+0.02),A[i],w,color=cols[i] if i<2 else t['bg'],edgecolor=t['s1'] if i==2 else cols[i],
                    linewidth=1.6 if i==2 else 0,hatch='////' if i==2 else None,label=labs[i],zorder=3)
        for b,v in zip(bars,A[i]):
            ax.text(b.get_x()+b.get_width()/2,v+1,f'{v:.0f}',ha='center',va='bottom',fontsize=10,color=t['text'])
    for j in range(3):
        g=100*(A[2][j]/A[0][j]-1)
        ax.text(x[j],max(A[0][j],A[2][j])+9,f'+{g:.0f}% fps',ha='center',fontsize=11,fontweight='bold',color=t['text'])
    ax.set_xticks(x); ax.set_xticklabels(sit,color=t['text'],fontsize=10)
    ax.set_ylabel('Frames per second (higher is better)',color=t['text2'],fontsize=10)
    ax.set_ylim(0,125); ax.tick_params(axis='y',colors=t['text2'],labelsize=9); ax.tick_params(axis='x',length=0)
    ax.grid(axis='y',color=t['grid'],linewidth=0.8,zorder=0)
    for s in ax.spines.values(): s.set_visible(False)
    hatch_patch=Patch(facecolor=t['bg'],edgecolor=t['s1'],hatch='////',label=labs[2])
    leg=ax.legend(handles=[Patch(color=cols[0],label=labs[0]),Patch(color=cols[1],label=labs[1]),hatch_patch],
                  loc='upper right',frameon=False,fontsize=9,labelcolor=t['text'])
    ax.set_title('X3Perf frame rate vs the game\'s own code',loc='left',color=t['text'],fontsize=13,fontweight='bold',pad=12)
    fig.text(0.01,0.012,'Dell Latitude 7430, X3TC 3.4 Steam. Game vs X3Perf: one matched A/B run, overnight-1.19.23 (18 h, 112 battles).\n'
             'Walk fallback: its measured change in overnight-1.19.24 (67 h, 403 battles), applied to the X3Perf bars.',color=t['text2'],fontsize=7.5,va='bottom')
    fig.tight_layout(rect=(0,0.07,1,1)); fig.savefig(fn,facecolor=t['bg'],dpi=200); plt.close(fig)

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
print([round(v,1) for row in A for v in row])
