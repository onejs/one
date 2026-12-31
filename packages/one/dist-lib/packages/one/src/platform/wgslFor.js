var f=new Map;function g(a){let c=a.replace(/\/\/[^\n]*/g,"").replace(/\/\*[^]*?\*\//g," ").replace(/[ \t]*\n\s*/g,`
`),t="",r=[],n=0,e=0;for(let{0:s,index:o}of c.matchAll(/[{};]/g)){if(s==="{"?e++:s==="}"&&e--,e||s==="{")continue;let i=c.slice(n,o+1).trim();n=o+1,/^(?:enable|requires|diagnostic)\b/.test(i)&&(t+=`${i}
`);let l=/\b(?:fn|struct|alias|const|override|var(?:\s*<[^>]*>)?)\s+(\w+)/.exec(i);l&&r.push({name:l[1],text:i,uses:i.match(/\b[A-Za-z_]\w*/g)})}return{directives:t,declarations:r}}function d(a,c){let t=f.get(a);t||f.set(a,t=g(a));let r=new Map(t.declarations.map(e=>[e.name,e])),n=new Set(c);for(let e of n)for(let s of r.get(e)?.uses??[])r.has(s)&&n.add(s);return t.directives+t.declarations.filter(e=>n.has(e.name)).map(e=>e.text).join(`
`)}export{d as wgslFor};
