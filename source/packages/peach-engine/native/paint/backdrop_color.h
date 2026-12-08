#pragma once
#include "../core/style/color_parse.h"
#include "../core/style/style_policy.h"
#include <array>
#include <string_view>

namespace peach_backdrop {
using Channels=std::array<std::string_view,4>;
inline size_t space(const std::string& text, size_t at) {
  while (const auto width=peach_style_policy::spaceAt(text,at)) at+=width;
  return at;
}
inline bool digit(char c) { return c>='0' && c<='9'; }
inline bool arguments(const std::string& text, size_t at, int channel, int count,
    int separator, bool percentages, Channels& values) {
  at=space(text,at);
  const size_t start=at;
  if (at<text.size() && (text[at]=='+' || text[at]=='-')) ++at;
  bool decimal=false;
  while (at<text.size() && (digit(text[at]) || (!decimal && text[at]=='.'))) {
    if (text[at]=='.') decimal=true;
    ++at;
  }
  for (size_t end=at; end>start; --end) {
    if (!digit(text[end-1])) continue;
    size_t next=end;
    if (percentages && (channel==1 || channel==2)) {
      if (next>=text.size() || text[next]!='%') continue;
      ++next;
    }
    values[channel]=std::string_view(text).substr(start,next-start);
    next=space(text,next);
    if (channel+1==count) {
      if (next<text.size() && text[next]==')') return true;
      continue;
    }
    const char required=separator==1 ? ',' : separator==2 && channel==2 ? '/' : 0;
    if (required) {
      if (next>=text.size() || text[next]!=required) continue;
      ++next;
    } else if (separator!=3 && next<text.size() && text[next]==',') ++next;
    if (arguments(text,next,channel+1,count,separator,percentages,values)) return true;
  }
  return false;
}
inline bool function(const std::string& text, const char* name, int count, int separator,
    bool percentages, Channels& values) {
  const std::string prefix=std::string(name)+"(";
  for (size_t at=text.find(prefix); at!=std::string_view::npos; at=text.find(prefix,at+1))
    if (arguments(text,at+prefix.size(),0,count,separator,percentages,values)) return true;
  return false;
}
inline double number(std::string_view text) { return std::strtod(std::string(text).c_str(),nullptr); }
inline double unit(double value) { return std::min(1.0,std::max(0.0,value)); }
inline float byte(double value) { return std::isfinite(value) ? static_cast<float>(std::floor(value*255+0.5)/255) : 0; }
inline double hue(double value) { return std::fmod(std::fmod(value,360)+360,360)/360; }
inline double channel(double p, double q, double t) {
  if (t<0) t+=1;
  if (t>1) t-=1;
  if (t<1.0/6) return p+(q-p)*6*t;
  if (t<0.5) return q;
  if (t<2.0/3) return p+(q-p)*(2.0/3-t)*6;
  return p;
}
inline bool normalizedColor(const std::string& text, float out[4]) {
  if (text=="burntsienna") {
    out[0]=234.0f/255; out[1]=126.0f/255; out[2]=93.0f/255; out[3]=1; return true;
  }
  const bool keyword=!text.empty() && std::all_of(text.begin(),text.end(),[](char c){return c>='a' && c<='z';});
  const bool hex=(text.size()==4 || text.size()==5 || text.size()==7 || text.size()==9) && text[0]=='#' &&
    std::all_of(text.begin()+1,text.end(),[](char c){return digit(c) || (c>='a'&&c<='f') || (c>='A'&&c<='F');});
  if (keyword || hex) return peach_style_store::parseCssColor(text,out);
  Channels values;
  bool alpha=false;
  for (const char* name:{"rgba","rgb"}) {
    if (function(text,name,3,0,false,values) ||
        (alpha=function(text,name,4,1,false,values)) ||
        (alpha=function(text,name,4,2,false,values))) {
      for (int i=0;i<3;i++) out[i]=static_cast<float>(std::min(255.0,std::max(0.0,std::trunc(number(values[i]))))/255);
      out[3]=alpha?byte(unit(number(values[3]))):1;
      return true;
    }
  }
  int type=0;
  if (function(text,"hsl",3,0,true,values)) type=1;
  else if ((alpha=function(text,"hsla",4,1,true,values)) ||
           (alpha=function(text,"hsla",4,2,true,values))) type=1;
  else if (function(text,"hwb",3,3,true,values)) type=2;
  else if ((alpha=function(text,"hwb",4,2,true,values))) type=2;
  if (!type) return false;
  const double h=hue(number(values[0]));
  const double a=unit(number(values[1])/100);
  const double b=unit(number(values[2])/100);
  if (type==1) {
    const double q=b<0.5?b*(1+a):b+a-b*a, p=2*b-q;
    for (int i=0;i<3;i++) out[i]=byte(channel(p,q,h+(i==0?1.0/3:i==1?0:-1.0/3)));
  } else if (a+b>=1) {
    out[0]=out[1]=out[2]=byte(a/(a+b));
  } else {
    for (int i=0;i<3;i++) out[i]=byte(channel(0,1,h+(i==0?1.0/3:i==1?0:-1.0/3))*(1-a-b)+a);
  }
  out[3]=alpha?byte(unit(number(values[3]))):1;
  return true;
}
}
