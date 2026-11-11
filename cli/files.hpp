// Local file and image helpers; Snes9x LICENSE.
#pragma once
#include <zlib.h>
#include "sha256.h"
static std::vector<uint8_t> read_file(const fs::path& path, size_t limit) {
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    if(!f) throw Error("FILE_ERROR","Cannot open file: "+path.u8string());
    auto n=f.tellg(); if(n<0 || uint64_t(n)>limit) throw Error("OUT_OF_RANGE","File exceeds size limit");
    std::vector<uint8_t> b(static_cast<size_t>(n));f.seekg(0);
    if(n && !f.read(reinterpret_cast<char*>(b.data()),n)) throw Error("FILE_ERROR","Cannot read file");
    return b;
}
static void write_file(const fs::path& path,const std::vector<uint8_t>& b,bool overwrite) {
    if(fs::exists(path) && !overwrite) throw Error("FILE_EXISTS","Pass overwrite=true to replace file");
    std::ofstream f(path,std::ios::binary|std::ios::trunc);
    if(!f || (!b.empty() && !f.write(reinterpret_cast<const char*>(b.data()),b.size()))) throw Error("FILE_ERROR","Cannot write file: "+path.u8string());
    f.close();if(!f) throw Error("FILE_ERROR","Cannot finish writing file");
}
static std::string hash_bytes(const std::vector<uint8_t>& b) {
    unsigned char h[32];sha256sum(const_cast<unsigned char*>(b.data()),unsigned(b.size()),h);
    static const char* digits="0123456789abcdef";std::string s;
    for(auto v:h) {s+=digits[v>>4];s+=digits[v&15];}return s;
}
static void be32(std::vector<uint8_t>& b,uint32_t n) {for(int i=24;i>=0;i-=8)b.push_back(uint8_t(n>>i));}
static void chunk(std::vector<uint8_t>& b,const char* type,const std::vector<uint8_t>& data) {
    be32(b,uint32_t(data.size()));size_t pos=b.size();b.insert(b.end(),type,type+4);b.insert(b.end(),data.begin(),data.end());
    be32(b,uint32_t(crc32(0,b.data()+pos,uInt(4+data.size()))));
}
static std::vector<uint8_t> png_rgb(const std::vector<uint8_t>& rgb,unsigned w,unsigned h) {
    std::vector<uint8_t> raw;raw.reserve(size_t(h)*(w*3+1));
    for(unsigned y=0;y<h;y++){raw.push_back(0);raw.insert(raw.end(),rgb.begin()+size_t(y)*w*3,rgb.begin()+size_t(y+1)*w*3);}
    uLongf size=compressBound(uLong(raw.size()));std::vector<uint8_t> compressed(size);
    if(compress2(compressed.data(),&size,raw.data(),uLong(raw.size()),6)!=Z_OK)throw Error("IMAGE_ERROR","PNG compression failed");
    compressed.resize(size);std::vector<uint8_t> out={137,80,78,71,13,10,26,10},hdr;
    be32(hdr,w);be32(hdr,h);hdr.insert(hdr.end(),{8,2,0,0,0});chunk(out,"IHDR",hdr);chunk(out,"IDAT",compressed);chunk(out,"IEND",{});return out;
}
