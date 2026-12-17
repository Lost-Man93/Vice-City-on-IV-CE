#include <assert.h>
#include <stdio.h>
#include "../budget_policy.h"
#include "../guard_policy.h"
static const BudgetPolicy P={256,512,64,1100,400,700,250,450,128,1024};
/* world: free space falls as the extra fills */
static int run(int base,int n,int*flips){BudgetState s={256,0};int dir=0;*flips=0;int minfree=9999;
 for(int i=0;i<n;i++){int o=s.extra,f=base-s.extra;if(f<minfree)minfree=f;budget_next(&P,&s,f,f/2,8000);
  assert(s.extra>=0&&s.extra<=P.max);int d=(s.extra>o)-(s.extra<o);if(d&&dir&&d!=dir)++*flips;if(d)dir=d;}
 printf("free at no extra %4d -> settles at +%3d, %d reversals\n",base,s.extra,*flips);return s.extra;}
int main(void){int f;
 assert(run(2400,400,&f)==512&&f==0);assert(run(1500,400,&f)>=256&&f==0);assert(run(1000,400,&f)==256&&f==0);
 assert(run(800,400,&f)<=128&&f==0);assert(run(500,400,&f)==0&&f==0);
 for(int b=300;b<3000;b+=7){BudgetState s={256,0};int dir=0,fl=0;for(int i=0;i<600;i++){int o=s.extra;budget_next(&P,&s,b-o,2000,8000);int d=(s.extra>o)-(s.extra<o);if(d&&dir&&d!=dir)fl++;if(d)dir=d;}assert(fl<=1);}
 BudgetState s={512,0};budget_next(&P,&s,600,300,8000);assert(s.extra==448);budget_next(&P,&s,400,300,8000);assert(s.extra==0);
 for(int i=0;i<50;i++)budget_next(&P,&s,2000,1500,500);assert(s.extra==0); /* no growth without RAM */
 for(int i=0;i<5;i++)budget_next(&P,&s,2000,1500,5000);assert(s.extra==64);

 /* reserve: release below the low limits, take again only well above the growth limits, at most 3 times */
 {GuardPolicy g=guard_policy(256,700,250,1100,400);assert(g.rearmFree==1356&&g.rearmGap==656);
  GuardState r={1,0};assert(guard_next(&g,&r,2000,1500)==GUARD_KEEP);assert(guard_next(&g,&r,699,1500)==GUARD_RELEASE);
  assert(guard_next(&g,&r,2000,249)==GUARD_RELEASE);r.held=0;assert(guard_next(&g,&r,1355,2000)==GUARD_KEEP);
  assert(guard_next(&g,&r,1356,656)==GUARD_TAKE);r.rearms=3;assert(guard_next(&g,&r,4000,4000)==GUARD_KEEP);
  GuardPolicy off=guard_policy(0,700,250,1100,400);GuardState o={0,0};assert(guard_next(&off,&o,4000,4000)==GUARD_KEEP);
  /* world: base free without the block; taking it costs 256; release and take-back limits do not overlap, so it flips at most once */
  for(int b=300;b<3000;b+=13){GuardState s={1,0};int fl=0,last=1;for(int i=0;i<300;i++){int f=b-(s.held?256:0);int a=guard_next(&g,&s,f,f);
   if(a==GUARD_RELEASE)s.held=0;if(a==GUARD_TAKE){s.held=1;s.rearms++;}if(s.held!=last)fl++;last=s.held;}assert(fl<=1);}
  puts("reserve policy OK");}
 puts("policy OK");}
