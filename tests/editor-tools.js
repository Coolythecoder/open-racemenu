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
        openracemenu:{Model:{numeric:Number.isFinite}},getTimer:()=>1,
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
const presetMethods=functions(read('Presets'),['loadFile','isJson','trace','reloadSliders','cancelSync']);
const menuMethods=functions(read('Menu'),['presetDetails','pickDialog','keyDown','flush']);
const browserMenu=functions(read('../../Presets/openrm/PresetBrowser'),['settingsAction']);
const host=functions(read('PresetHost'),['onPresetDetails']);
const apply=functions(read('PresetApply'),['begin','tick','cancel']);
function fixture() {
    timers.clear();
    const events=[];
    const noop=()=>{};
    const file={path:'Data/SKSE/Plugins/CharGen/Presets/Example.jslot', name:'Example'};
    const state={undo:2,redo:1,recovery:true};
    const bridge={
        api:{}, enabled:true,
        available(name){return this.enabled && name==='EditorAction';},
        event(name){events.push([name]);},
        nativeCall(name,args){
            if(name!=='EditorAction'){events.push([name]);return false;}
            const [action,data]=args;
            events.push([action,JSON.parse(JSON.stringify(data))]);
            if(action===this.fail){data.message='Rejected';return true;}
            if(action==='status'||action==='checkpoint')Object.assign(data,state);
            if(action==='discard')state.recovery=false;
            if(action==='inspect'){
                data.allowed=!!data.repair;
                data.issues=['Missing optional hair'];
            }
            return false;
        }
    };
    const m={...menuMethods,bridge,mode:1,pendingRace:false,
        ui:{dialog:{input:{text:''}}},textEntry:{active:false},editingText:()=>false,
        sculpt:{leave:noop},endSliderDrag:noop,status(message){this.message=message;},
        renderDialog:noop,publishReadiness:noop,bottomHints:noop,
        colors:{changingSlider:noop,clearTextureColors:noop,applyPreset(){events.push(['colours']);},presetTintCount:()=>0},
        setMode(mode){this.mode=mode;},
        showList(title,rows,scope,method,message){
            this.modal={kind:'list',title,items:rows,filtered:rows,scope,method,message,selected:0,offset:0,pageSize:8};
        },
        closeDialog(){this.modal=undefined;},
        confirm(title,message,scope,method,context){this.modal={kind:'confirm',title,message,scope,method,context};},
        accept(){
            const d=this.modal;
            assert.equal(d.kind,'confirm');
            this.closeDialog();
            d.scope[d.method](d.context);
        }
    };
    m.presetBrowser={...host,menu:m,showDetails(){events.push(['oldDetails']);},
        view:{target:file,contextProblem:true,settingsOpen:()=>false}};
    m.presets={...presetMethods,menu:m,bridge,application:{}};
    const editor=Object.create(tools);
    m.editorTools=editor;editor.EditorTools(m);
    const click=key=>{
        const row=m.modal.items.find(d=>d.action===key||d.bit===key);
        assert(row,'missing '+key);
        m.pickDialog(row);
    };
    const names=()=>events.map(row=>row[0]);
    return {m,editor,bridge,file,events,names,click};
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
console.log('Editor tools passed. Covered debounce, failure, history, recovery, all 11 groups, repair, confirmation, controller, legacy loading and tint synchronization.');
