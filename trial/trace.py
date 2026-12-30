import sys
d='packages/peach-engine/core-abi/windows/'
def sub(p,prs):
    s=open(d+p,encoding='utf8',newline='').read()
    crlf='\r\n' in s
    s=s.replace('\r\n','\n')
    for a,b in prs:
        assert s.count(a)==1,(p,s.count(a),a); s=s.replace(a,b)
    open(d+p,'w',encoding='utf8',newline='').write(s)
sub('Controls.h',[('namespace peach::windows_host {\n','''#include <cstdio>
namespace peach::windows_host {
template <class... Args> void trace(const char* format, Args... args) {
  std::fprintf(stderr, "[%llu] ", (unsigned long long)GetTickCount64());
  std::fprintf(stderr, format, args...);
  std::fputc('\\n', stderr);
  std::fflush(stderr);
}
''')])
sub('Controls.cpp',[
('    control.kind = kind;\n    control.element = create(node, control);\n','    control.kind = kind;\n    trace("mount %llu %s", (unsigned long long)node, to_string(kind).c_str());\n    control.element = create(node, control);\n'),
('    button.Click([this, node](const auto&, const auto&) { send','    button.Click([this, node](const auto&, const auto&) { trace("click %llu", (unsigned long long)node); send'),
('    control.element.GotFocus([this, node](const auto&, const auto&) {\n','    control.element.GotFocus([this, node](const auto&, const auto&) {\n      trace("got focus %llu", (unsigned long long)node);\n'),
('    control.element.LostFocus([this, node](const auto&, const auto&) {\n','    control.element.LostFocus([this, node](const auto&, const auto&) {\n      trace("lost focus %llu", (unsigned long long)node);\n'),
])
sub('Host.cpp',[
('    window_.Show();\n','    window_.Show();\n    peach::windows_host::trace("shown");\n'),
('    if (phase == PEACH_POINTER_DOWN) {\n      if (point','    if (phase == PEACH_POINTER_DOWN) {\n      const auto hit = peach_mount_hit_test(core_, surface_, p.X, p.Y);\n      peach::windows_host::trace("page press %.0f %.0f hit %llu control %d", p.X, p.Y, (unsigned long long)hit, int(controls_.contains(hit)));\n      if (point'),
('    const bool repeat = phase == PEACH_KEY_DOWN','    peach::windows_host::trace("page key %d %u", int(phase), unsigned(args.VirtualKey()));\n    const bool repeat = phase == PEACH_KEY_DOWN'),
])
