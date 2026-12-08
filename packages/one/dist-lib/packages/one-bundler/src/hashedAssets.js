import{createHash as r}from"node:crypto";var a="c";function i(e,t){return r("sha256").update(e).digest("hex").slice(0,t)}export{i as assetHash,a as hashedAssetDirectory};
