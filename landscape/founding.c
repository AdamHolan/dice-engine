// C2b.3. Each dry sample is a possible communal planting site.
// Read a regional surface followed by its habitat. No city coordinates.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "region.h"
#include "habitat.h"

enum { HOMES=7, FIELDS=14, RANGE=2200, NEAR=850, MODES=2 };
static Site land[N];
static Habitat env[N];
static int wet, refine;
typedef struct {
    float score, oak, homes, fields;
    int32_t shore, effort, adapted, home[HOMES], field[FIELDS];
} Plan;
_Static_assert(sizeof(Plan)==112,"plan wire format");

#include "walk_heap.h"

static int effort(int i){return wet?env[i].wet_difficulty:env[i].difficulty;}
static int exposure(int i){return wet?env[i].wet_flood:env[i].flood;}
static int steps[N][8];
static const int delta[]={1,-1,W,-W,W+1,W-1,1-W,-W-1};
static void edges(void)
{
    for(int i=0;i<N;i++){
        cost[i]=INT32_MAX;
        if(land[i].water) continue;
        for(int k=0;k<8;k++){
            int j=i+delta[k];
            if(j<0||j>=N||abs(i%W-j%W)>1) continue;
            if(k>=4 && (land[i/W*W+j%W].water||land[j/W*W+i%W].water)) continue;
            if(land[j].water){
                // Collect water at a bank. No walking on water or marsh.
                if(k<4 && land[j].water!=MARSH) steps[i][k]=-1;
                continue;
            }
            steps[i][k]=(k<4?125:177)*(200+effort(i)+effort(j))/200;
        }
    }
}

typedef struct {int index; float value;} Choice;
static void insert(Choice *a,int n,int i,float value)
{
    if(value<=a[n-1].value) return;
    int k=n-1;
    while(k && value>a[k-1].value){a[k]=a[k-1];k--;}
    a[k]=(Choice){i,value};
}

// One trial preference per household, independent of later family portfolios.
// Keep 7 alternatives per household: at most six can be occupied by others.
static void bid(Choice bids[HOMES][HOMES],int i,int d,float common,float saving)
{
    Habitat h=env[i];
    float preferences[HOMES]={h.fertility,100-exposure(i),100-land[i].slope,
        h.collection,h.timber,100-effort(i),100-d*100.f/NEAR};
    for(int j=0;j<HOMES;j++)
        insert(bids[j],HOMES,i,common+.20f*(preferences[j]-60)+saving);
}

// Allocate the next site to the household losing the most by taking its
// second choice. This is a heuristic, not a global optimum.
static int assign(Choice bids[HOMES][HOMES],Choice result[HOMES])
{
    for(int turn=0;turn<HOMES;turn++){
        float gap=-1;
        int who=-1;
        Choice pick={0};
        for(int j=0;j<HOMES;j++){
            if(result[j].value) continue;
            Choice first={0},second={0};
            for(int k=0;k<HOMES;k++){
                Choice c=bids[j][k];
                if(!c.value) break;
                int used=0;
                for(int t=0;t<HOMES;t++)
                    if(result[t].value && result[t].index==c.index) used=1;
                if(used) continue;
                if(first.value){second=c;break;}
                first=c;
            }
            if(!first.value) return 0;
            float loss=second.value?first.value-second.value:1000;
            if(loss>gap){gap=loss;who=j;pick=first;}
        }
        result[who]=pick;
    }
    return 1;
}

// Scouts may test crossings of a single mapped stream or river cell.
// These are potential expedition crossings, not confirmed local fords.
static int scout(int start,int crossings)
{
    if(land[start].water) return 2;
    relax(start,0);
    while(count){
        int i=pop();
        for(int k=0;k<8;k++){
            int edge=steps[i][k];
            if(edge>0) relax(i+delta[k],cost[i]+edge);
            if(crossings && edge<0){
                int j=i+delta[k],far=j+delta[k];
                if(far<0 || far>=N || abs(far%W-i%W)>2 || land[far].water) continue;
                if(land[j].water==BROOK || land[j].water==CHANNEL)
                    relax(far,cost[i]+(land[j].water==BROOK?600:1800));
            }
        }
    }
    return fwrite(cost,sizeof(cost),1,stdout)==1?0:1;
}

static void evaluate(int root,Plan plans[MODES])
{
    while(reached) cost[visited[--reached]]=INT32_MAX;
    if(land[root].water) return;
    Choice houses[MODES][HOMES]={0},fields[FIELDS+HOMES]={0};
    Choice bids[HOMES][HOMES]={0};
    int shore=-1;
    relax(root,0);
    while(count){
        int i=pop(),d=cost[i];
        Habitat h=env[i];
        if(i!=root){
            if(d<=NEAR && exposure(i)<50 && land[i].slope<=40){
                // Grow from scratch or save establishment work by guiding a
                // mature stand. No inference about individual trunks.
                float home=0.35f*h.fertility+0.35f*(100-exposure(i))
                          +0.15f*(100-land[i].slope)+0.15f*h.collection-0.028f*d;
                insert(houses[0],HOMES,i,home);
                float saving=h.maturity>=60 && land[i].woods>=50 ? .22f*h.timber:0;
                if(refine) bid(bids,i,d,home,saving);
                else insert(houses[1],HOMES,i,home+saving);
            }
            if(h.field && exposure(i)<60)
                insert(fields,FIELDS+HOMES,i,h.field/(1+d/1450.f));
        }
        for(int k=0;k<8;k++){
            int edge=steps[i][k];
            if(edge<0 && shore<0) shore=i;
            if(edge>0 && d+edge<=RANGE) relax(i+delta[k],d+edge);
        }
    }
    if(shore<0 || exposure(root)>=50 || land[root].slope>40) return;
    if(refine && !assign(bids,houses[1])) return;
    for(int m=0;m<MODES;m++){
        if(!houses[m][HOMES-1].value) continue;
        Plan p={.shore=shore,.effort=cost[shore]};
        for(int j=0;j<HOMES;j++){
            int i=p.home[j]=houses[m][j].index;
            p.homes+=houses[m][j].value/HOMES;
            if(m && env[i].maturity>=60 && land[i].woods>=50) p.adapted++;
        }
        // Best 21 suffice even if all seven homes displace field choices.
        int n=0;
        for(int j=0;j<FIELDS+HOMES && n<FIELDS && fields[j].value;j++){
            int i=fields[j].index,k=0;
            while(k<HOMES && p.home[k]!=i) k++;
            if(k<HOMES) continue;
            p.field[n++]=i;
            p.fields+=fields[j].value/FIELDS;
        }
        if(n<FIELDS) continue;
        p.oak=.5f*env[root].fertility+.5f*(100-exposure(root));
        p.score=.20f*p.oak+.35f*p.homes+.30f*p.fields+.15f*100*(1-p.effort/(float)RANGE);
        plans[m]=p;
    }
}

int main(int argc,char **argv)
{
    if(argc<2 || argc>3) return 2;
    refine=!strcmp(argv[1],"mixed") || !strcmp(argv[1],"mixed-wet");
    int survey=!strcmp(argv[1],"scout") || !strcmp(argv[1],"cross");
    wet=!strcmp(argv[1],"wet") || !strcmp(argv[1],"mixed-wet");
    if(!refine && !survey && !wet && strcmp(argv[1],"normal")) return 2;
    if(fread(land,sizeof(Site),N,stdin)!=N || fread(env,sizeof(Habitat),N,stdin)!=N) return 2;
    edges();
    // Optional batch of native int32 sample IDs after the two surfaces.
    // Reuse the edge table for paired evaluation of fixed candidate sets.
    if(argc==3 && !strcmp(argv[2],"batch")){
        if(survey) return 2;
        int32_t root;
        size_t bytes;
        while((bytes=fread(&root,1,sizeof(root),stdin))==sizeof(root)){
            if(root<0 || root>=N) return 2;
            Plan plans[MODES]={0};
            evaluate(root,plans);
            if(fwrite(plans,sizeof(plans),1,stdout)!=1) return 1;
        }
        return bytes || ferror(stdin) ? 2 : 0;
    }
    int start=argc==3?atoi(argv[2]):0;
    if(start<0 || start>=N) return 2;
    if(survey) return argc==3?scout(start,!strcmp(argv[1],"cross")):2;
    for(int i=start;i<(argc==3?start+1:N);i++){
        Plan plans[MODES]={0};
        evaluate(i,plans);
        if(fwrite(plans,sizeof(plans),1,stdout)!=1) return 1;
    }
    return 0;
}
