p='packages/peach-engine/core-abi/windows/Host.cpp'
s=open(p,encoding='utf8',newline='').read()
a='  ~Host() {'
assert s.count(a)==1
s=s.replace(a,a+' surface_ = 0;')
open(p,'w',encoding='utf8',newline='').write(s)
