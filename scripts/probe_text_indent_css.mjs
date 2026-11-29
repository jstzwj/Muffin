// Regenerate the text-indent regressions from Chromium used geometry.
//
// A case is one Markdown block and the HTML a browser makes of it. The
// reference stores where each word's caret starts, relative to the content box
// of the block that holds it, so a native run can ask its own layout the same
// question for the same source offset.
//
//   node scripts/probe_text_indent_css.mjs
//   MUFFIN_PLAYWRIGHT_MODULE=<dir>/playwright/index.mjs CHROME_EXECUTABLE=<chrome> node ...
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath, pathToFileURL} from 'node:url';
import {browserLayoutFont, loadBrowserLayoutFont} from './browser_layout_font.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const moduleName = process.env.MUFFIN_PLAYWRIGHT_MODULE;
const {chromium} = await import(moduleName ? pathToFileURL(path.resolve(moduleName)).href : 'playwright');
const browser = await chromium.launch({headless:true,
  ...(process.env.CHROME_EXECUTABLE ? {executablePath:process.env.CHROME_EXECUTABLE} : {})});
const base = fs.readFileSync(path.join(root, 'resources/themes/document-base.css'), 'utf8');
const font = browserLayoutFont(root);
const auditDir = process.env.MUFFIN_THEME_AUDIT_DIR;
if (auditDir) fs.mkdirSync(auditDir,{recursive:true});
const pinFont = '#write,#write *{font-family:MuffinFixtureSans!important}';
const words = 'alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron pi rho';
const pixel = 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kgAAAABJRU5ErkJggg==';
const image = `<img src="${pixel}">`;
// A hard break is typed the Markdown way, with two spaces, and is a <br> in HTML.
const hardBreak = 'alpha beta gamma delta  \nepsilon zeta eta theta iota kappa';
const paragraph = (id, css, text = words) =>
  ({id, css, html:`<p>${text.replace(/  \n/g, '<br>')}</p>`, markdown:text});
// A native list keeps a marker column as wide as the list's padding, and the
// browser must leave the same room for the words to wrap at the same places.
const list = {html:`<ul><li>${words}</li></ul>`, target:'li', markdown:`- ${words}`};
const cases = [
  paragraph('none', ''),
  paragraph('first-2em', 'p{text-indent:2em}'),
  paragraph('first-40px', 'p{text-indent:40px}'),
  paragraph('percent', 'p{text-indent:10%}'),
  paragraph('calc', 'p{text-indent:calc(1em + 12px)}'),
  paragraph('hanging', 'p{text-indent:40px hanging}'),
  paragraph('center', 'p{text-indent:40px;text-align:center}'),
  paragraph('right', 'p{text-indent:40px;text-align:right}'),
  paragraph('justify', 'p{text-indent:40px;text-align:justify}'),
  {id:'inherited-2em', css:'#write{text-indent:2em}', html:`<p>${words}</p><h2>Heading sample</h2>`,
    markdown:`${words}\n\n## Heading sample`},
  paragraph('inherited-larger-font', '#write{font-size:20px;text-indent:2em}p{font-size:40px}'),
  paragraph('explicit-initial', '#write{text-indent:40px}p{text-indent:initial}'),
  paragraph('hard-break', 'p{text-indent:40px}', hardBreak),
  paragraph('each-line', 'p{text-indent:40px each-line}', hardBreak),
  paragraph('hanging-each-line', 'p{text-indent:40px hanging each-line}', hardBreak),
  {id:'list-item', ...list, css:'ul{padding-left:60px}li{list-style:none;text-indent:40px}'},
  {id:'list-item-inherited', ...list, css:'ul{padding-left:60px;text-indent:40px}li{list-style:none}'},
  {id:'quote', css:'blockquote{text-indent:40px}', html:`<blockquote><p>${words}</p></blockquote>`,
    target:'blockquote p', markdown:`> ${words}`},
  {id:'heading', css:'h2{text-indent:40px}', html:`<h2>${words}</h2>`, target:'h2', markdown:`## ${words}`},
  {id:'image-first', css:'p{text-indent:40px}img{width:120px;height:10px}',
    html:`<p>${image}${words}</p>`, markdown:`![i](${pixel})${words}`},
  {id:'image-only', css:'p{text-indent:40px}img{width:120px;height:10px}',
    html:`<p>${image}</p>`, markdown:`![i](${pixel})`},
  {id:'image-wide', css:'p{text-indent:40px}img{width:300px;height:10px}',
    html:`<p>${image}</p>`, markdown:`![i](${pixel})`},
];
const width = 300;
try {
  const page = await browser.newPage({viewport:{width:960,height:1600},deviceScaleFactor:1});
  for (const entry of cases) {
    entry.css=`#write{padding:0;margin:0;max-width:none;width:${width}px}p,h2,li{margin:0;font-size:16px;line-height:20px}`+
      `blockquote,ul{margin:0;padding:0}${entry.css}${pinFont}`;
    await page.setContent(`<!doctype html><style>${font.css}${base}${entry.css}</style><div id="write">${entry.html}</div>`);
    await loadBrowserLayoutFont(page,font);
    if (auditDir) await page.screenshot({path:path.join(auditDir,`text-indent-${entry.id}-browser.png`),fullPage:true});
    entry.target = entry.target || 'p';
    entry.expected = await page.evaluate(target=>{
      const p=document.querySelector(target),r=p.getBoundingClientRect(),s=getComputedStyle(p);
      const origin={x:r.left+parseFloat(s.borderLeftWidth)+parseFloat(s.paddingLeft),
                    y:r.top+parseFloat(s.borderTopWidth)+parseFloat(s.paddingTop)};
      const at=offset=>{const walker=document.createTreeWalker(p,NodeFilter.SHOW_TEXT);let node,used=0;
        while((node=walker.nextNode())){if(offset<used+node.data.length){const range=document.createRange();
          range.setStart(node,offset-used);range.collapse(true);return range.getClientRects()[0];}used+=node.data.length;}};
      const lines=[];const lineOf=top=>{const i=lines.findIndex(t=>Math.abs(t-top)<2);if(i<0)lines.push(top);return i<0?lines.length-1:i;};
      const words=[];let used=0;
      // A forced break ends a word, and so does the end of a text node.
      for(const node of (function* walk(){const w=document.createTreeWalker(p,NodeFilter.SHOW_TEXT);let n;while((n=w.nextNode()))yield n;})()){
        for(const match of node.data.matchAll(/[^\s]+/g)){const rect=at(used+match.index);if(!rect)continue;
          words.push({t:match[0],offset:used+match.index,x:rect.left-origin.x,line:lineOf(rect.top)});}
        used+=node.data.length;}
      const images=[...p.querySelectorAll('img')].map(n=>{const b=n.getBoundingClientRect();
        return {left:b.left-origin.x,top:b.top-origin.y,width:b.width,height:b.height};});
      const first=at(0);
      return {width:r.width,height:r.height,words,images,
              caret0:first?{x:first.left-origin.x,line:lineOf(first.top)}:null};
    },entry.target);
    if (process.env.MUFFIN_PROBE_PRINT) console.log(entry.id, JSON.stringify(entry.expected));
  }
  const output={browser:await browser.version(),viewport:{width,height:1600},font:font.metadata,
                cases:cases.map(({id,css,html,markdown,target,expected})=>({id,css,html,markdown,target,expected}))};
  fs.writeFileSync(path.join(root,'tests/fixtures/theme/text-indent-browser.json'),JSON.stringify(output,null,2)+'\n');
} finally {await browser.close();}
