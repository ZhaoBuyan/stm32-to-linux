import csv,json,uuid,zipfile,html
from pathlib import Path
root=Path('硬件设计'); out=root/'02_设计工程/F429项目底板'; rec=root/'03_核对与设计记录/核对资料'
rows=list(csv.DictReader((rec/'BTB固定引脚表_初版.csv').open(encoding='utf-8-sig')))
seq=0
def uid():
 global seq
 seq+=1; return 'gge'+str(seq)
def txt(x,y,s,kind='L',anchor='start'):
 return f'T~{kind}~{x}~{y}~0~#000080~Arial~9pt~~~~comment~{s}~1~{anchor}~{uid()}~0~'
shapes=[txt(100,60,'F429 carrier V0.1 - BTB interface'),txt(100,85,'DRAFT: mating connector and footprint pending verification; NOT FOR FABRICATION'),txt(100,110,'5V from core board; local 3V3 regulator required if needed. No external 5V input connected.')]
svg=['<svg xmlns="http://www.w3.org/2000/svg" width="1500" height="1190" viewBox="0 0 1500 1190"><rect width="1500" height="1190" fill="white"/>']
def st(x,y,t,size=12,anchor='start',color='#123'):
 svg.append(f'<text x="{x}" y="{y}" font-family="Arial" font-size="{size}" text-anchor="{anchor}" fill="{color}">{html.escape(t)}</text>')
st(100,60,'F429 carrier V0.1 - BTB interface',22);st(100,90,'DRAFT - connector mating, footprint and mechanical spacing pending',16)
for idx,cn in enumerate(['CN1','CN2']):
 cx=400+idx*680; top=200
 body=[f'R~{cx-70}~{top-20}~~~140~820~#000080~1~0~none~{uid()}~0',txt(cx,top-60,cn,'P','middle'),txt(cx,top-40,'BTB_2x40_P0.8_PENDING','N','middle')]
 svg.append(f'<rect x="{cx-70}" y="{top-20}" width="140" height="820" fill="none" stroke="#000080"/>');st(cx,top-55,cn,18,'middle');st(cx,top-35,'2x40 P0.8',12,'middle')
 group=[r for r in rows if r['连接器']==cn]
 for r in group:
  n=int(r['物理脚号']); net=r['核心板网络']; y=top+((n-1)//2)*20; left=n%2==1; x=cx-90 if left else cx+90; sign=1 if left else -1; rot=180 if left else 0; inner=x+sign*24; anchor='start' if left else 'end'; number_x=x+sign*10
  body.append(f'P~show~0~{n}~{x}~{y}~{rot}~{uid()}~0^^{x}~{y}^^M {x} {y} h {sign*20}~#880000^^0~{inner}~{y+3}~0~{n}~{anchor}~~7pt~#000080^^1~{number_x}~{y-3}~0~{n}~{anchor}~~7pt~#000080^^0~{x+sign*17}~{y}^^0~M {x} {y}')
  end=x-sign*70; anch='end' if left else 'start'; labelx=end-sign*3
  shapes.append(f'W~{x} {y} {end} {y}~#008800~1~0~none~{uid()}~0')
  shapes.append(f'N~{end}~{y}~0~#0000FF~{net}~{uid()}~{anch}~{labelx}~{y-2}~Arial~9pt~0')
  svg.append(f'<line x1="{cx-sign*70}" y1="{y}" x2="{end}" y2="{y}" stroke="#08783a"/>'); st(number_x,y-3,str(n),10,anchor);st(labelx,y-2,net,12,anch)
 attr='package``nameAlias`Value`Value`BTB_2x40_P0.8_PENDING`spicePre`X`spiceSymbolName`BTB80`BOM_Manufacturer Part`PENDING`'
 shapes.append(f'LIB~{cx}~{top+390}~{attr}~~0~{uid()}~{uuid.uuid4().hex}~~0~~yes~yes#@$'+'#@$'.join(body))
shapes += [txt(100,1070,'PA13 / PA14 / NRST reserved for SWD. BOOT0 reserved for boot configuration.'),txt(100,1095,'FMC, SDRAM and onboard peripheral pin conflicts must be reviewed before assigning external loads.'),txt(100,1120,'VBAT is an isolated named stub only, with no battery or 5V connection in this draft.')]
st(100,1080,'5V: CN2 75/77/78/79/80. VBAT: CN2 74 (no load connected).',14);st(100,1110,'No PCB footprint assigned. This sheet fixes core-board pin mapping only.',14)
svg.append('</svg>')
data={'head':{'docType':'1','editorVersion':'6.5.22','newgId':True,'c_para':{'Prefix Start':'1'},'c_spiceCmd':None},'canvas':'CA~1500~1190~#FFFFFF~yes~#CCCCCC~5~1500~1190~line~5~pixel~5~0~0','shape':shapes,'BBox':{'x':80,'y':40,'width':1340,'height':1100},'colors':{}}
file=out/'F429底板_V0.1_BTB接口_标准版导入.json';file.write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding='utf-8')
(out/'BTB接口预览.svg').write_text(''.join(svg),encoding='utf-8')
with zipfile.ZipFile(out/'F429底板_V0.1_标准版导入.zip','w',zipfile.ZIP_DEFLATED) as z:z.write(file,file.name)
# Verify the generated electrical primitives against the source pin table.
loaded=json.loads(file.read_text(encoding='utf-8')); libs=[s for s in loaded['shape'] if s.startswith('LIB~')];labels=[s for s in loaded['shape'] if s.startswith('N~')]; wires=[s for s in loaded['shape'] if s.startswith('W~')]
assert len(libs)==2 and len(labels)==len(wires)==160
for lib in libs:
 pins=[s for s in lib.split('#@$')[1:] if s.startswith('P~')]
 assert sorted(int(s.split('~')[3]) for s in pins)==list(range(1,81))
for c,lib in zip(['CN1','CN2'],libs):
 pins=[s for s in lib.split('#@$')[1:] if s.startswith('P~')]
 for r,pin in zip([r for r in rows if r['连接器']==c],pins):
  fields=pin.split('^^')[0].split('~');x,y=fields[4:6]
  wire=[w for w in wires if w.split('~')[1].startswith(f'{x} {y} ')]; assert len(wire)==1
  end=wire[0].split('~')[1].split()[2:];match=[n for n in labels if n.split('~')[1:3]==end];assert len(match)==1 and match[0].split('~')[5]==r['核心板网络']
(out/'校验记录.txt').write_text('JSON解析通过；2只连接器；每只脚号1-80唯一完整；160条导线与160个网络标签逐脚匹配CSV。\n未在立创EDA中导入验证；尚未完成ERC、封装绑定或PCB设计。\n',encoding='utf-8')
(out/'README.md').write_text('''# F429项目底板 V0.1

本目录为新设计，与参考资料分开。

- F429底板_V0.1_BTB接口_标准版导入.json：按官方标准版格式生成的可编辑原理图导入源。
- F429底板_V0.1_标准版导入.zip：同一原理图的压缩包。
- BTB接口预览.svg：辅助核对图，不是工程源文件。
- 校验记录.txt：脚号、连线、网络标签一致性检查结果。

专业版支持导入标准版JSON：文件→导入→嘉立创EDA（标准版）。官方说明：https://prodocs.lceda.cn/cn/import-export/import-easyeda/

状态：已生成，未完成软件内导入验证，不是已验证的专业版epro工程。软件控制请求被拒绝，未绕过权限继续操作。
两个BTB的全部160脚已添加同名网络，尚未绑定封装或外设。VBAT仅保留网络线头，没有接入电源。GPIO尚未对外连接。
C18202210暂不写入采购BOM，需核对与现有核心板的配对兼容性。
''',encoding='utf-8')
(root/'目录说明.md').write_text('''# 硬件设计目录

- 01_参考资料：上传的原始资料。野火核心板与原底板、BTB规格书、STM32 MB1455各自分类，文件内容保持原样。
- 02_设计工程/F429项目底板：本次新建原理图导入源及校验记录。
- 03_核对与设计记录/核对资料：引脚表、设计说明及PDF页面预览。

MB1455参考工程保持压缩包形式归档，未与F429底板合并。
''',encoding='utf-8')
print('Generated and checked: 2 connectors, 160 pins, 160 wires, 160 net labels')
