import hashlib,subprocess as sp,sys
from pathlib import Path
from tempfile import TemporaryDirectory
base,output,jar=map(lambda path: Path(path).resolve(),sys.argv[1:])
if output.exists(): raise FileExistsError(output)
tmp=TemporaryDirectory()
r=Path(tmp.name)
if hashlib.sha256(base.read_bytes()).hexdigest()!='09366cd31cc37bcc8442d0783a24666537a9316e660b31b34ee181842c740007':
 raise ValueError('Expected the original Fusion HUD 3.1.0 PipboyTabs.swf')
java=['java','-XX:ActiveProcessorCount=2','-Xmx512m','-jar',str(jar)]
def run(args):
 p=sp.run(java+args,cwd=r,capture_output=True,timeout=100)
 print(p.stdout.decode(errors='replace')[-420:],p.stderr.decode(errors='replace')[-400:])
 p.check_returncode()
i='FusionItemCondition'
j='CSFJuryPanel'
run(['-format','script:pcode','-selectclass',i+','+j,'-export','script','pc',str(base)])
cmd=['-replace',str(base),'bars.swf']
def method(cls,name,idx,changes):
 src='\n'.join(l.strip() for l in (r/'pc/scripts'/(cls+'.pcode')).read_text(encoding='utf-8-sig').splitlines())
 ns='PackageNamespace("")' if name in ('Render','update') else f'PrivateNamespace("{cls}")'
 start=src.index('\nmethod\n',src.index(f'trait method QName({ns},"{name}")'))+1
 body=src[start:src.index('end ; method',start)+12]
 for a,b in changes:
  assert body.count(a)==1,(name,a,body.count(a))
  body=body.replace(a,b)
 file=name+'.pcode'
 (r/file).write_text(body,encoding='utf8')
 cmd.extend([cls,file,str(idx)])
def prop(key):return 'QName(PackageNamespace(""),"'+key+'")'
def member(key,cls=j):return 'Multiname("'+key+'",[PackageNamespace(""),PrivateNamespace("'+cls+'")])'
def align(source):
 return f'''{source}
getproperty {prop("conditionNumberAlign")}
iffalse defaultAlign
{source}
getproperty {prop("conditionNumberAlign")}
jump validAlign
defaultAlign:
pushstring "center"
validAlign:'''
method(i,'Render',259,[('pushstring "CND"','pushstring "$ItemInfo_CND"'),('pushbyte 80\nsetlocal 37\npushbyte 18','pushint 136\nsetlocal 37\npushbyte 22')])
method(i,'numberField',252,[('pushstring "center"',align('getlocal0\ngetproperty '+member('_code',i)+'\ncallproperty '+member('listOptions',i)+', 0'))])
options=prop('conditionBarOptions')
method(j,'update',113,[('ofs010a:\ngetlocal0',f'''ofs010a:
getlocal 12
getlocal1
getproperty {member("listOptions")}
iffalse noOptions
getlocal1
callproperty {member("listOptions")}, 0
jump saveOptions
noOptions:
newobject 0
saveOptions:
setproperty {options}
getlocal0''')])
method(j,'draw',122,[('setlocal 20',f'''getlocal1
getproperty {options}
getproperty {prop("conditionNumbers")}
add
getlocal1
getproperty {options}
getproperty {prop("conditionNumberAlign")}
add
convert_s
setlocal 20''')])
opts='getlocal0\ngetproperty '+member('model')+'\ngetproperty '+options
enabled=opts+'\ngetproperty '+prop('conditionNumbers')
method(j,'bar',116,[('maxstack 9','maxstack 16'),('localcount 25','localcount 26'),('returnvoid\nofs013f:', 'jump ofs02ca\nofs013f:'),
('iffalse ofs013f',f'''iffalse ofs013f
{enabled}
iftrue ofs02ca'''),
('ofs013f:\ngetlocal 11\ngetlocal 6',f'''ofs013f:
getlocal 11
getlocal 6
{enabled}
iffalse normalOpacity
pushdouble 0.35
jump ofs0158
normalOpacity:'''),
('getlocal 4\npushbyte 2\ndivide\npushbyte 2\nsubtract\ngetlocal 24\npushbyte 4',f'''{enabled}
iffalse normalExtra
getlocal 4
pushbyte 3
subtract
jump yReady
normalExtra:
getlocal 4
pushbyte 2
divide
pushbyte 2
subtract
yReady:
getlocal 24
{enabled}
iffalse normalHeight
pushbyte 2
jump drawExtra
normalHeight:
pushbyte 4
drawExtra:'''),
('ofs02ca:\nreturnvoid',f'''ofs02ca:
{enabled}
iffalse done
{align(opts)}
setlocal 25
getlocal0
getlex {prop("Math")}
getlocal 8
pushbyte 0
iflt originalValue
getlocal 8
jump percentage
originalValue:
getlocal 5
percentage:
pushbyte 100
multiply
callproperty {prop("round")}, 1
pushstring "%"
add
convert_s
getlocal1
getlocal 9
pushbyte 3
multiply
add
getlocal2
getlocal 10
add
getlocal 9
pushint 130
multiply
getlocal 10
pushbyte 14
multiply
getlocal 6
getlocal 25
callpropvoid {member("label")}, 7
getlocal0
getlocal0
getproperty {member("fields")}
getlocal0
getproperty {member("used")}
pushbyte 1
subtract
getproperty MultinameL([PackageNamespace("")])
callpropvoid {member("addChild")}, 1
done:
returnvoid''')])
run(cmd)
run(['-selectclass',i+','+j,'-export','script','verify','bars.swf'])

for cls,keys in [(i,['$ItemInfo_CND','conditionNumberAlign',':int = 136',':int = 22']),(j,['conditionBarOptions','conditionNumberAlign','Math.round((param8 >= 0 ? param8 : param5) * 100)','this.addChild(this.fields[this.used - 1])'])]:
 source=(r/'verify/scripts'/(cls+'.as')).read_text(encoding='utf-8-sig')
 if "§§" in source or not all(key in source for key in keys):raise ValueError(cls)
with output.open('xb') as file:file.write((r/'bars.swf').read_bytes())
tmp.cleanup()
