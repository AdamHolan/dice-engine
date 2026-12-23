// Indexed binary heap, reset only the cells reached in the previous walk.
static int cost[N],pos[N],heap[N],count,visited[N],reached;
static int better(int a,int b){return cost[a]<cost[b] || (cost[a]==cost[b] && a<b);}
static void put(int k,int i){heap[k]=i;pos[i]=k;}
static void relax(int i,int value)
{
    if(cost[i]<=value) return;
    int k=pos[i];
    if(cost[i]==INT32_MAX){visited[reached++]=i;k=count++;}
    cost[i]=value;
    while(k && better(i,heap[(k-1)/2])){
        put(k,heap[(k-1)/2]);
        k=(k-1)/2;
    }
    put(k,i);
}
static int pop(void)
{
    int i=heap[0],j=heap[--count],k=0;
    while(k*2+1<count){
        int c=k*2+1;
        if(c+1<count && better(heap[c+1],heap[c])) c++;
        if(!better(heap[c],j)) break;
        put(k,heap[c]);k=c;
    }
    put(k,j);
    return i;
}
