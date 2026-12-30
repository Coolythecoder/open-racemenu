// Exercise the actual AS2 functions as ECMAScript, without launching Skyrim.
// Run from this repository with node tests/editor-tools.js
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const read = file => fs.readFileSync(path.join(__dirname, '../source/actionscript/OpenRaceMenu/openracemenu',file+'.as'), 'utf8');
function method(source, name) {
    const first = source.indexOf('function '+name+'(');
    assert.notEqual(first,-1,name);
    let depth=0;
    for (let i=source.indexOf('{',first);i<source.length;i++) {
        if (source[i]==='{') ++depth;
        if (source[i]==='}' && !--depth) return source.slice(first,i+1);
    }
    throw new Error('Incomplete method '+name);
}
function functions(source, names) {
    const code=names.map(name=>method(source,name)).join('\n');
    return vm.runInNewContext(code+'\n({'+names.join(',')+'})', {
        openracemenu:{Model:{numeric:Number.isFinite},Widgets:{tr:s=>s}},getTimer:()=>1,
        Selection:{setFocus(){}},
        gfx:{ui:{NavigationCode:{ENTER:'enter',GAMEPAD_A:'gamepad_A',GAMEPAD_B:'gamepad_B',TAB:'tab'}}},
        clearInterval(token){timers.delete(token);},
        setInterval(owner,what,delay){const id=++last;timers.set(id,{owner,what,delay});return id;}
    }, {timeout:1000});
}
let last=0;
const timers=new Map();
function tick(delay) {
    assert.equal(timers.size,1);
    const [{owner,what,delay:ms}]=timers.values();
    assert.equal(ms,delay);
    owner[what]();
}
const src=read('EditorTools');
const tools=functions(src, Array.from(src.matchAll(/\bfunction (\w+)\(/g), m=>m[1]));
const presetMethods=functions(read('Presets'),['loadFile','isJson','validName','trace','reloadSliders','cancelSync']);
const menuMethods=functions(read('Menu'),['presetDetails','pickDialog','keyDown','flush','adjustSlider',
    'inputDialog','acceptDialog','closeDialog','confirm','confirmationReply','back','filterDialog','navigate']);
const entryMethods=functions(read('TextEntry'),['onResult','handleInput']);
const sculptMethods=functions(read('Sculpt'),['showHistory','goTo','actionName','endGesture','startGesture',
    'clearUnlocked','clearSculpt','importHead','leave']);
const browserMenu=functions(read('../../Presets/openrm/PresetBrowser'),['settingsAction']);
const host=functions(read('PresetHost'),['onPresetDetails']);
const apply=functions(read('PresetApply'),['begin','tick','cancel']);
function fixture(modern=false) {
    timers.clear();
    const events=[];
    const noop=()=>{};
    const file={path:'Data/SKSE/Plugins/CharGen/Presets/Example.jslot', name:'Example'};
    const state={undo:2,redo:1,recovery:true};
    if(modern)Object.assign(state,{blendSupported:true,compareSupported:true,hasA:false,hasB:false,layersSupported:true});
    const layers=[{name:'Layer 1',visible:true,opacity:100}];
    const looks=[],projects=[];
    function save(names,data){
        const exists=names.some(n=>n.toLowerCase()===data.fileName.toLowerCase());
        if(exists&&!data.overwrite)data.exists=true;
        if(!exists)names.push(data.fileName);
    }
    let active=0;
    const bridge={
        api:{plugins:{OpenRaceMenuPreviews:{
            ShowConfirmation(title,message){bridge.question={title,message};return true;},
            CancelConfirmation:noop
        }}},enabled:true,textInput:noop,
        available(name){return this.enabled && name==='EditorAction';},
        event(name){events.push([name]);},
        nativeCall(name,args){
            if(name!=='EditorAction'){
                events.push([name]);
                if(name==='GoToAction')return args[0];
                if(name==='GetMeshes')return [{name:'Head',visible:true,locked:true}];
                return name.startsWith('Begin');
            }
            const [action,data]=args;
            events.push([action,JSON.parse(JSON.stringify(data))]);
            if(action===this.fail){data.message='Rejected';return true;}
            if(action==='status'||action==='checkpoint')Object.assign(data,state);
            if(action==='discard')state.recovery=false;
            if(action==='storeA')state.hasA=true;
            if(action==='storeB')state.hasB=true;
            if(action==='listLooks')data.names=looks.slice();
            if(action==='saveA'||action==='saveB')save(looks,data);
            if(action==='loadA'||action==='loadB'){
                if(!looks.includes(data.fileName)){data.message='Missing look';return true;}
                state['has'+action.slice(-1)]=true;
            }
            if(action==='inspect'){
                data.allowed=!!data.repair||data.blend<100;
                data.issues=['Missing optional hair'];
            }
            if(action==='layers'){
                const {command,index,value}=data;
                if(this.reject===command){data.error='Layer rejected';return true;}
                if(command==='add')active=layers.push({name:'Layer '+(layers.length+1),visible:true,opacity:100})-1;
                if(command==='select')active=index;
                if(command==='delete'){layers.splice(index,1);active=0;}
                if(command==='visible'||command==='opacity')layers[index][command]=value;
                if(command==='listProjects')data.names=projects.slice();
                if(command==='saveProject')save(projects,data);
                if(command==='loadProject'){
                    if(!projects.includes(data.fileName)){data.error='Missing project';return true;}
                    layers.splice(0,layers.length,{name:'Layer 2',visible:true,opacity:63});active=0;
                }
                Object.assign(data,{active,layers:layers.map(layer=>({...layer})),limit:8,
                    resetHistory:!['list','listProjects','saveProject'].includes(command)});
            }
            return false;
        }
    };
    const m={...menuMethods,bridge,mode:1,pendingRace:false,confirmationToken:0,root:{},
        ui:{dialog:{input:{text:''}},meshHint:{},meshCursor:{}},textEntry:{active:false},editingText:()=>false,
        leftList:{active:()=>false},updateModalAppearance:noop,renderModeTabs:noop,
        endSliderDrag:noop,status(message){this.message=message;},
        renderDialog:noop,publishReadiness:noop,bottomHints:noop,
        colors:{changingSlider:noop,clearTextureColors:noop,applyPreset(){events.push(['colours']);},presetTintCount:()=>0},
        setMode(mode){this.mode=mode;},
        showList(title,rows,scope,method,message){
            this.modal={kind:'list',title,items:rows,filtered:rows,scope,method,message,selected:0,offset:0,pageSize:8};
        },
        accept(accepted=true){
            const d=this.modal;
            assert.equal(d.kind,'nativeConfirm');
            this.root.ormConfirmationReply={token:d.token,accepted};
            this.confirmationReply();
        }
    };
    m.sculpt={...sculptMethods,menu:m,bridge,history:[],historyIndex:-1,hide:noop,render:noop};
    m.textEntry={...entryMethods,menu:m,active:false,
        open(title,text,message,max){this.active=true;this.text=text;this.limit=max;},
        close(){this.active=false;},value(){return this.text;},
        ui:{entry:{GetValidName:()=>true,onAccept:()=>m.textEntry.onResult({nameChanged:true}),
            onCancel:()=>m.textEntry.onResult({nameChanged:false})}}};
    m.presetBrowser={...host,menu:m,showDetails(){events.push(['oldDetails']);},
        view:{target:file,contextProblem:true,settingsOpen:()=>false}};
    m.presets={...presetMethods,menu:m,bridge,application:{}};
    const editor=Object.create(tools);
    m.editorTools=editor;editor.EditorTools(m);
    const click=key=>{
        const row=m.modal.items.find(d=>typeof key==='function'?key(d):d.action===key||d.bit===key);
        assert(row,'missing '+key);
        m.pickDialog(row);
    };
    const names=()=>events.map(row=>row[0]);
    return {m,editor,bridge,file,events,names,click,state,looks,projects};
}
{
    const {m,bridge,editor,names,events}=fixture();
    editor.ready();assert.deepEqual(events[0],['checkpoint',{baseline:true}]);
    assert.match(m.message,/Unfinished edits/);
    // Hundreds of changes must never produce hundreds of checkpoint writes.
    for(let i=0;i<500;i++)editor.changed();
    m.dragSlider={};tick(900);m.dragSlider=undefined;
    m.modal={kind:'color'};tick(900);m.modal=undefined;
    m.sculpt.gesture='Paint';tick(900);m.sculpt.gesture=undefined;
    assert.deepEqual(names(),['checkpoint']);
    tick(900);assert.deepEqual(names(),['checkpoint','checkpoint']);assert.equal(timers.size,0);
    bridge.fail='checkpoint';editor.changed();tick(900);assert.equal(timers.size,0);
    assert.equal(m.message,'Rejected');
    editor.changed();editor.stop(true);editor.stop(false);
    assert.equal(timers.size,0);assert.equal(names().filter(s=>s==='finish').length,1);
}
{
    // Inspect even if native race/sex detection failed, without loading a preset.
    const {m,editor,events,names,click,file}=fixture();
    assert(m.keyDown(73,false));click('check');
    assert.deepEqual(events.at(-1),['inspect',{path:file.path}]);
    assert(m.modal.items.some(row=>row.issue==='Missing optional hair'));
    assert(!m.modal.items.some(row=>row.action==='apply'));
    click('parts');click('review');assert.equal(editor.mask,0);
    assert.equal(m.modal.title,'Choose parts');
    click('all');assert.equal(editor.mask,2047);click('all');assert.equal(editor.mask,0);
    for(let bit=1;bit<=1024;bit*=2){click(bit);assert.equal(editor.mask,bit);click(bit);}
    click(2);click(64);click('review');
    assert(!m.modal.items.some(row=>row.action==='apply'));
    click('parts');click('repair');click('review');
    const request={path:file.path,mask:66,repair:true};
    assert.deepEqual(events.at(-1),['inspect',request]);
    click('apply');assert(!names().includes('select'));
    m.accept();assert.deepEqual(events.at(-2),['select',request]);
    tick(500);
    assert.deepEqual(names().slice(-5),['select','RSM_RequestTintSave','ReloadSliders','RSM_RequestTintLoad','colours']);
    assert.equal(m.mode,0);assert.equal(timers.size,0);assert(!names().includes('LoadPreset'));
}
{
    const {m,editor,click,names}=fixture();
    // Controller list options should stay available with an empty preset folder.
    m.presetBrowser.view.target=undefined;
    browserMenu.settingsAction.call({owner:m.presetBrowser,closeSettings(){},interactive:()=>true},0);
    assert(m.modal.items.find(x=>x.action==='parts').disabled);
    click('undo');tick(500);assert.equal(m.mode,0);
    m.keyDown(73,false);click('redo');tick(500);
    editor.open();click('recover');assert(!names().includes('recover'));m.accept();tick(500);
    editor.open();click('discard');assert(!names().includes('discard'));m.accept();
    editor.open();assert(!m.modal.items.some(x=>x.action==='recover'));
    click('save');assert.equal(names().at(-1),'checkpoint');
    for(const action of ['undo','redo','recover','discard'])assert.equal(names().filter(s=>s===action).length,1);
}
{
    const {m,editor,bridge,names,click}=fixture();
    editor.open();bridge.fail='undo';click('undo');
    assert.equal(m.message,'Rejected');assert.equal(m.presets.sync,undefined);
    assert(!names().includes('ReloadSliders'));assert.equal(timers.size,0);
    bridge.enabled=false;m.presetDetails();assert.equal(names().at(-1),'oldDetails');
    editor.changed();assert.equal(timers.size,0);
}
{
    const {m,events,file,names}=fixture();
    m.pending={callback:'Shape',value:0.2,addon:true};
    const context={race:25,sex:1,label:'Nord'};
    m.model={races:[{formId:25}]};
    m.presets.application={...apply,menu:m,playerContext:()=>context};
    m.presets.application.begin({file,context});
    tick(500);tick(900);
    assert.deepEqual(names(),['ReadPreset','RSM_SliderChange','checkpoint','LoadPreset','RSM_RequestTintSave','ReloadSliders','RSM_RequestTintLoad','colours','checkpoint']);
    assert.equal(events.at(-1)[1].baseline,undefined);
}
{
    // A 1.4 provider understands EditorAction but lacks the new flags.
    const {m,editor,names,click}=fixture();
    editor.open();assert(!m.modal.items.some(row=>row.action==='compare'));
    click('parts');assert(!m.modal.items.some(row=>row.action==='strength'));
    click(1);assert(!('blend' in editor.request()));
    m.back();m.back();assert.equal(m.modal,undefined);
    m.sculpt.layersEnabled=editor.beginLayers();m.sculpt.showHistory();
    assert(!m.modal.items.some(row=>row.action==='layers'));assert(!names().includes('layers'));
}
{
    const {m,editor,file,events,names,click,bridge}=fixture(true);
    editor.open();click('parts');click(2);click('repair');
    assert.equal(editor.request().blend,100);
    click('strength');click('less');m.back();assert.equal(editor.blend,100);
    click('strength');click(d=>d.amount===50);
    // Only hair was selected. Hiding ineligible groups must disable Apply.
    assert.equal(editor.selectedMask(),0);click('review');assert(!names().includes('inspect'));
    assert.deepEqual(m.modal.items.filter(row=>row.bit).map(row=>row.bit).join(','),'1,4,8,16,64,128');
    assert(!m.modal.items.some(row=>row.action==='repair'));
    click('all');assert.equal(editor.selectedMask(),221);
    click('all');assert.equal(editor.selectedMask(),0);
    click('strength');click(d=>d.amount===100);assert.equal(editor.selectedMask(),2);
    assert.equal(editor.request().repair,true);
    click('all');click('strength');m.adjustSlider(-400);assert.equal(editor.amount.value,1);
    m.adjustSlider(400);assert.equal(editor.amount.value,100);
    m.adjustSlider(-40);click('less');click('use');assert.equal(editor.blend,59);
    click('review');
    const req={path:file.path,mask:221,repair:false,blend:59};
    assert.deepEqual(events.at(-1),['inspect',req]);
    click(d=>d.issue);m.accept();assert.deepEqual(events.at(-1),['inspect',req]);
    click('apply');assert.match(bridge.question.message,/59%/);
    m.accept(false);assert(!names().includes('select'));
    assert.equal(m.modal.title,'Review selection');assert.deepEqual(events.at(-1),['inspect',req]);
    click('apply');m.accept();assert.deepEqual(events.at(-2),['select',req]);tick(500);
    assert.equal(m.mode,0);assert.equal(timers.size,0);
}
{
    const {m,editor,bridge,state,names,click}=fixture(true);
    m.mode=0;editor.open();click('compare');click('recallA');assert(!names().includes('recallA'));
    assert(!m.modal.items.some(row=>['looks','saveA','saveB'].includes(row.action)));
    click('storeA');assert(state.hasA);assert.equal(timers.size,0);
    click('storeA');m.accept(false);assert.equal(names().filter(n=>n==='storeA').length,1);
    assert.equal(m.modal.title,'Compare A / B');
    click('storeA');m.accept();assert.equal(names().filter(n=>n==='storeA').length,2);
    bridge.fail='storeB';click('storeB');assert(!state.hasB);assert.equal(m.message,'Rejected');
    bridge.fail=undefined;click('storeB');m.back();assert.equal(m.modal.title,'Appearance history');
    click('compare');click('recallA');tick(500);
    assert.deepEqual(names().slice(-5),['recallA','RSM_RequestTintSave','ReloadSliders','RSM_RequestTintLoad','colours']);
    editor.open();click('compare');bridge.fail='recallB';click('recallB');
    assert.equal(m.message,'Rejected');assert.equal(m.presets.sync,undefined);assert.equal(timers.size,0);
    bridge.fail=undefined;editor.open();click('compare');click('recallB');tick(500);
    assert.equal(names().filter(n=>n==='ReloadSliders').length,2);
    // Native status owns context changes. A former slot must no longer be selectable.
    state.hasB=false;editor.open();click('compare');click('recallB');
    assert.equal(m.modal.title,'Compare A / B');m.disposed=true;m.closeDialog();assert.equal(m.modal,undefined);
}
{
    const {m,editor,bridge,events,names,click}=fixture(true);
    const s=m.sculpt;
    m.mode=3;s.active=true;s.session=true;s.layersEnabled=editor.beginLayers();
    s.history=[{type:1,stroke:3,part:'Head'}];s.names=['','','Inflate'];s.historyIndex=0;
    s.showHistory();click('layers');assert.equal(s.history.length,1);m.back();
    assert.equal(m.modal.title,'History');click(d=>d.historyIndex===-1);
    assert.equal(s.historyIndex,-1);assert.equal(names().at(-1),'GoToAction');
    s.showHistory();click('layers');
    assert(!m.modal.items.some(row=>['projects','saveProject'].includes(row.action)));
    click(d=>d.index===0);click('delete');
    assert.equal(m.modal.title,'Layer 1');m.back();click('add');
    assert.equal(editor.layerData.active,1);assert.equal(s.historyIndex,-1);assert.equal(s.history.length,0);
    assert.equal(m.modal,undefined);tick(900);
    s.showHistory();click('layers');click(d=>d.index===0);click('select');
    assert.equal(editor.layerData.active,0);assert.equal(m.modal,undefined);
    s.showHistory();click('layers');click(d=>d.index===0);
    bridge.reject='visible';click('visible');assert.match(m.message,/rejected/);assert(editor.canSculpt());
    bridge.reject=undefined;click('visible');assert(!editor.canSculpt());
    assert.deepEqual(events.at(-1),['layers',{command:'visible',index:0,value:false}]);
    s.brush=2;s.pointerHeld=true;assert(!s.startGesture('Paint',{x:10,y:20}));assert(!s.pointerHeld);
    s.clearSculpt();s.clearUnlocked();s.importHead();
    assert(!names().includes('BeginPaintMesh'));assert(!names().includes('ClearSculptData'));
    click('visible');click('opacity');click(d=>d.amount===0);
    assert.deepEqual(events.at(-1),['layers',{command:'opacity',index:0,value:0}]);assert(!editor.canSculpt());
    click('opacity');click(d=>d.amount===75);assert(!editor.canSculpt());
    click('opacity');m.adjustSlider(25);m.back();assert.equal(editor.layerData.layers[0].opacity,75);
    click('opacity');click(d=>d.amount===100);assert(editor.canSculpt());
    click('delete');m.accept(false);assert.equal(m.modal.title,'Layer 1');
    click('delete');m.accept();assert.equal(editor.layerData.layers.length,1);
    m.back();m.back();assert.equal(m.modal,undefined);tick(900);
    assert(!names().includes('ReleaseMorphEditor'));assert(!names().includes('ReloadSliders'));
    s.leave();assert.equal(editor.layerData,undefined);assert.equal(names().at(-1),'ReleaseMorphEditor');
}
{
    const {m,editor,state,bridge,events,looks,names,click}=fixture(true);
    state.looksSupported=true;
    m.mode=0;editor.open();click('compare');
    click('saveB');assert(!names().includes('listLooks'));
    click('looks');assert.equal(m.modal.items[0].disabled,true);m.back();
    click('storeA');looks.push('look a 01','Look A 03');
    click('saveA');assert.equal(m.textEntry.text,'Look A 02');assert.equal(m.textEntry.limit,48);
    const pad=navEquivalent=>m.textEntry.handleInput({value:'keyDown',navEquivalent});
    pad('gamepad_B');assert.equal(m.modal.title,'Compare A / B');assert(!names().includes('saveA'));
    click('saveA');pad('gamepad_A');assert.deepEqual(events.at(-2),['saveA',{fileName:'Look A 02'}]);
    click('saveA');
    for(const invalid of ['..','bad/name',' leading','trailing.','CON','x'.repeat(49)]){
        m.textEntry.text=invalid;m.acceptDialog();assert.equal(m.modal.kind,'input');
    }
    assert.equal(names().filter(n=>n==='saveA').length,1);
    m.textEntry.text='Look A 02';m.acceptDialog();assert.equal(m.modal.kind,'nativeConfirm');
    m.accept(false);assert.equal(m.modal.title,'Compare A / B');assert(!events.some(e=>e[1]?.overwrite));
    click('saveA');m.textEntry.text='LOOK A 02';m.textEntry.handleInput({value:'keyDown'},13);
    m.accept();assert.deepEqual(events.at(-2),['saveA',{fileName:'LOOK A 02',overwrite:true}]);
    assert.equal(timers.size,0);
    for(let i=0;i<12;i++)looks.push('Style '+i);
    click('looks');m.navigate(11);assert(m.modal.offset>0);m.filterDialog('style 9');assert.equal(m.modal.filtered.length,1);
    m.acceptDialog();assert.equal(m.modal.title,'Style 9');m.back();assert.equal(m.modal.title,'Saved looks');
    click(d=>d.name==='Style 9');click('loadA');m.accept(false);
    assert.equal(m.modal.title,'Style 9');assert(!names().includes('loadA'));
    click('loadA');m.accept();assert.deepEqual(events.at(-2),['loadA',{fileName:'Style 9'}]);
    click('looks');click(d=>d.name==='Style 10');click('loadB');
    assert.deepEqual(events.at(-2),['loadB',{fileName:'Style 10'}]);
    assert.equal(m.modal.filtered[m.modal.selected].action,'recallB');
    assert(!names().includes('ReloadSliders'));assert(!names().includes('checkpoint'));
    m.acceptDialog();tick(500);assert.equal(names().filter(n=>n==='ReloadSliders').length,1);
    editor.open();click('compare');bridge.fail='listLooks';click('saveB');
    assert.equal(m.modal.title,'Compare A / B');assert.equal(m.message,'Rejected');
    bridge.fail='saveB';click('saveB');m.acceptDialog();assert.equal(m.message,'Rejected');
    bridge.fail=undefined;click('saveB');assert.equal(m.textEntry.text,'Look B 02');pad('gamepad_A');
    assert.deepEqual(events.at(-2),['saveB',{fileName:'Look B 02'}]);
    click('looks');click(d=>d.name==='Style 1');click('loadA');
    looks.splice(looks.indexOf('Style 1'),1);m.accept();
    assert.equal(m.message,'Missing look');assert.equal(m.modal.title,'Compare A / B');
    assert.equal(timers.size,0);
}
{
    const {m,editor,state,bridge,events,projects,names,click}=fixture(true);
    state.projectsSupported=true;
    const s=m.sculpt;
    m.mode=3;s.active=true;s.session=true;s.layersEnabled=editor.beginLayers();
    s.history=[{type:3,part:'Head'}];s.historyIndex=0;
    s.showHistory();click('layers');assert(!m.modal.items.some(row=>row.action==='looks'));
    assert(m.modal.items.some(row=>row.action==='projects'));
    click('projects');assert(m.modal.items[0].disabled);m.back();
    projects.push('Project 01');click('saveProject');assert.equal(m.textEntry.text,'Project 02');
    m.textEntry.handleInput({value:'keyDown'},27);assert.equal(m.modal.title,'Sculpt layers');
    click('saveProject');m.acceptDialog();
    assert.deepEqual(events.at(-1),['layers',{command:'saveProject',fileName:'Project 02'}]);
    click('saveProject');m.textEntry.text='Project 01';m.acceptDialog();m.accept(false);
    assert(!events.some(e=>e[1]?.overwrite));assert.equal(m.modal.title,'Sculpt layers');
    click('saveProject');m.textEntry.text='Project 01';m.acceptDialog();m.accept();
    assert.deepEqual(events.at(-1),['layers',{command:'saveProject',fileName:'Project 01',overwrite:true}]);
    assert.equal(s.history.length,1);assert.equal(timers.size,0);assert(!editor.dirty);
    bridge.reject='listProjects';click('projects');assert.equal(m.message,'Layer rejected');assert.equal(m.modal.title,'Sculpt layers');
    bridge.reject='saveProject';click('saveProject');m.acceptDialog();assert.equal(m.message,'Layer rejected');
    bridge.reject=undefined;click('saveProject');assert.equal(m.textEntry.text,'Project 04');m.back();
    click('projects');click(d=>d.fileName==='Project 02');
    assert.match(bridge.question.message,/masks and layers/);m.accept(false);assert.equal(m.modal.title,'Sculpt projects');
    assert(!events.some(e=>e[1]?.command==='loadProject'));
    bridge.reject='loadProject';click(d=>d.fileName==='Project 02');m.accept();
    assert.equal(s.historyIndex,0);assert.equal(m.message,'Layer rejected');assert.equal(timers.size,0);
    bridge.reject=undefined;click('projects');click(d=>d.fileName==='Project 02');m.accept();
    assert.deepEqual(events.at(-2),['layers',{command:'loadProject',fileName:'Project 02'}]);
    assert.equal(names().at(-1),'GetMeshes');assert(s.meshes[0].locked);
    assert.equal(s.history.length,0);assert.equal(s.historyIndex,-1);assert.equal(editor.layerData.layers[0].opacity,63);
    assert(!editor.canSculpt());assert.equal(m.modal.title,'Sculpt layers');m.back();m.back();tick(900);
    assert.equal(names().filter(n=>n==='checkpoint').length,1);
    assert(!names().includes('ReleaseMorphEditor'));assert(!names().includes('ReloadSliders'));
}
console.log('Editor tools passed. Covered named looks, Sculpt projects, overwrite, input, strength, A/B, layers, navigation, legacy fallback, history, recovery and tint sync.');
