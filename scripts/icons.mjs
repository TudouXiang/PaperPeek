// Optional: rebuild the checked-in OS icons with Node and librsvg.
import fs from 'node:fs';
import {execFileSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
const asset = name => fileURLToPath(new URL('../assets/' + name, import.meta.url));
const png = size => execFileSync("rsvg-convert",["-w",String(size),"-h",String(size),asset("paperpeek.svg")]);
const sizes=[16,20,24,32,40,48,64,128,256];
const pngs=sizes.map(png);
const index=Buffer.alloc(6+16*sizes.length);
index.writeUInt16LE(1,2);
index.writeUInt16LE(sizes.length,4);
let pos=index.length;
pngs.forEach((data,i)=>{
  const at=6+16*i;
  index[at]=index[at+1]=sizes[i]%256;
  index.writeUInt16LE(1,at+4);
  index.writeUInt16LE(32,at+6);
  index.writeUInt32LE(data.length,at+8);
  index.writeUInt32LE(pos,at+12);
  pos+=data.length;
});
fs.writeFileSync(asset("paperpeek.ico"),Buffer.concat([index,...pngs]));
const chunk=(key,data)=>{
  const meta=Buffer.alloc(8);
  meta.write(key);
  meta.writeUInt32BE(data.length+8,4);
  return Buffer.concat([meta,data]);
};
const items={icp4:16,icp5:32,icp6:64,ic07:128,ic08:256,ic09:512,ic10:1024};
fs.writeFileSync(asset("paperpeek.icns"),chunk("icns",Buffer.concat(
    Object.entries(items).map(([key,n])=>chunk(key,png(n))))));
