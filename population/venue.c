// Diagnostic adapter to the exact same dormant-page implementation.
#include "recognition.c"

typedef struct {
    int n;
    uint32_t keys[LIMIT];
    Sample totals;
    Trial rows[];
} World;

World *venue_new(int n,const uint32_t *keys)
{
    if (n<1 || n>LIMIT) return NULL;
    World *w=calloc(1,sizeof(World)+n*sizeof(Trial));
    if (!w) return NULL;
    w->n=n;
    unsigned char seen[LIMIT]={0};
    for (int i=0;i<n;i++) {
        if (keys[i]>=(unsigned)n || seen[keys[i]]) { free(w); return NULL; }
        seen[keys[i]]=1;
        w->keys[i]=keys[i];
        w->rows[i].best=-1;
    }
    return w;
}

void venue_free(World *w)
{
    for (int i=0;i<w->n;i++) free(w->rows[i].archive.data);
    free(w);
}

int venue_step(World *w,int day,const int *peers,const uint16_t *move_slots,int *out)
{
    for (int i=0;i<w->n;i++) {
        Trial *t=w->rows+i;
        int j=peers[i];
        if (j < -1 || j>=w->n || j==i ||
            update(t,i,j,day,move_slots,w->keys,&w->totals)<0) return 0;
        out[i]=t->best<0?-1:t->row[t->best].id;
    }
    return 1;
}

// Trusted harness checkpoints, one row per stable ID. Three uint16 fields
// then active (ID, score with promotion flag) triples and raw dormant pages.
int venue_save(World *w,int i,uint8_t *out)
{
    Trial *t=w->rows+i;
    Archive a=t->archive;
    uint16_t h[3]={t->count,t->best+1,a.used};
    memcpy(out,h,6);
    for (int k=0;k<t->count;k++) {
        Live v=t->row[k];
        out[6+3*k]=v.id;
        out[7+3*k]=v.id>>8;
        out[8+3*k]=v.score+16*v.lasting;
    }
    int len=6+3*t->count;
    if (a.used) memcpy(out+len,a.data,a.used);
    return len+a.used;
}

int venue_load(World *w,int i,const uint8_t *in,int len)
{
    uint16_t h[3];
    if (len<6 || i<0 || i>=w->n) return 0;
    memcpy(h,in,6);
    if (h[0]>=w->n || h[1]>h[0] || len!=6+3*h[0]+h[2]) return 0;
    Trial *t=w->rows+i;
    if (t->archive.data || t->count) return 0;
    Archive a={(uint8_t *)in+6+3*h[0],h[2],h[2]};
    if (!valid(&a) || contains(&a,w->keys[i])) return 0;
    for (unsigned pos=0;pos<a.used;pos+=span(a.data[pos+2])) {
        uint8_t *p=a.data+pos;
        for (unsigned b=0;b<128;b++)
            if (has(p,b) && page(p)*128+b>=(unsigned)w->n) return 0;
    }
    unsigned char seen[LIMIT]={0};
    for (int k=0;k<h[0];k++) {
        int id=in[6+3*k]+256*in[7+3*k],s=in[8+3*k];
        if (id>=w->n || id==i || seen[id] || !(s&15) || s>31 ||
            (s>=3 && s<16) || contains(&a,w->keys[id])) return 0;
        seen[id]=1;
        t->row[k]=(Live){id,s&15,s>>4};
    }
    if (a.used) {
        t->archive.data=malloc(a.used);
        if (!t->archive.data) return 0;
        memcpy(t->archive.data,a.data,a.used);
    }
    t->archive.used=t->archive.cap=a.used;
    t->count=h[0];
    t->best=h[1]-1;
    return 1;
}
