import{readFile as e}from"node:fs/promises";import{basename as a}from"node:path";import{frameworkFile as o}from"../../one-bundler/src/frameworkFiles.js";async function f(t,r){let n=await e(o("packages/one-native-engine/src/devtools/entry.mjs"),"utf8");if(!r)return n;let[s,i]=await Promise.all([e(o("packages/one-native-engine/src/devtools/devtools.mjs"),"utf8"),e(o("packages/one-native-engine/src/devtools/source-inspector.mjs"),"utf8")]);return`window.__oneProjectRoot=${JSON.stringify(a(t))};
${n}
${s}
${i}`}export{f as createWebDevtools};
