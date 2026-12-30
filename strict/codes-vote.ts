import {readdirSync, readFileSync, existsSync} from "fs";
const norm=(s:string)=>s.replace(/'[^']*'/g,"'_'").replace(/\d+/g,"N").slice(0,110);
function vote(refd:string, ours:string[], re:RegExp, name:string){
  const t=new Map<string,Map<string,number>>();
  for(const f of readdirSync(refd)){ const codes=new Map<number,Set<string>>();
    for(const l of readFileSync(refd+"/"+f,"utf8").split("\n")){const m=l.match(/:(\d+):\d+: (?:fatal )?error/), c=l.match(re); if(m&&c){const k=+m[1]; (codes.get(k)??codes.set(k,new Set()).get(k)!).add(c[1]);}}
    const seen=new Set<string>();
    for(const o of ours) if(existsSync(o+"/"+f)) for(const l of readFileSync(o+"/"+f,"utf8").split("\n")){const m=l.match(/:(\d+):\d+: error: (.*)/); if(!m) continue; const k=norm(m[2]), id=m[1]+k; if(seen.has(id)) continue; seen.add(id);
      const v=t.get(k)??t.set(k,new Map()).get(k)!; const cs=codes.get(+m[1]); if(!cs) v.set("-",(v.get("-")??0)+1); else for(const c of cs) v.set(c,(v.get(c)??0)+1/cs.size);}}
  let clear=0,split=0,none=0; const all=new Set<string>();
  for(const [k,v] of t){const r=[...v].filter(x=>x[0]!="-").sort((a,b)=>b[1]-a[1]); const tot=r.reduce((a,x)=>a+x[1],0); if(!r.length) none++; else if(r[0][1]/tot>=0.8) clear++, all.add(r[0][0]); else split++;}
  console.log(name,"messages",t.size,"one clear code",clear,"split between codes",split,"no reference error on the line",none,"distinct codes",all.size);
  if(process.argv[2]) for(const [k,v] of t){const r=[...v].filter(x=>x[0]!="-").sort((a,b)=>b[1]-a[1]); if(r.length>1&&r[0][1]/r.reduce((a,x)=>a+x[1],0)<0.8) console.log("  ",k.slice(0,90),"|",r.slice(0,4).map(x=>x[0]+":"+x[1].toFixed(1)).join(" "));}
}
vote("build/lax/sc",["build/lax/proven","build/lax/runtime"],/\[(SC\d{4})\]/,"C  ");
vote("build/codes/ref",["build/codes/our"],/\[(SCX\d{4})\]/,"C++");
