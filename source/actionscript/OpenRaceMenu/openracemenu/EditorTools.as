// The backend owns the snapshots. The movie keeps only the user's selection
// and one pending edit signal, never a second copy of the character.
class openracemenu.EditorTools
{
    var menu;var bridge;var file;var mask;var repair;var groups;
    var timer;var dirty;var warned;var stopped;

    function EditorTools(owner)
    {
        this.menu=owner;this.bridge=owner.bridge;
        this.groups=["Face and custom sliders","Hair and facial hair","Eyes and brows","Nose","Lips",
                     "Makeup and face tints","Sculpt","Body","Overlays","Skin","Transforms"];
        this.dirty=false;this.stopped=false;this.warned=false;
    }
    function available(){return !this.stopped&&this.bridge.available("EditorAction");}
    function call(action,data)
    {
        if(!this.available())return false;
        return this.bridge.nativeCall("EditorAction",[action,data])===false;
    }
    function ready()
    {
        if(!this.available())return;
        var state={baseline:true};
        if(!this.call("checkpoint",state))return;
        if(!this.warned&&state.recovery){
            this.warned=true;this.menu.status("Unfinished edits found. Open Presets > Tools to recover them.");
        }
    }
    function changed()
    {
        if(!this.available()||this.menu.disposed||this.menu.presets.sync!=undefined)return;
        this.dirty=true;this.schedule();
    }
    function schedule()
    {
        clearInterval(this.timer);this.timer=setInterval(this,"idle",900);
    }
    function idle()
    {
        clearInterval(this.timer);this.timer=undefined;
        if(!this.dirty||this.menu.disposed||!this.available())return;
        // A colour or part picker can roll back its live preview on Cancel.
        var m=this.menu;
        if(m.pendingRace||m.pending!=undefined||m.dragSlider!=undefined||m.modal!=undefined||
           m.sculpt.gesture!=undefined||m.presets.application.pending!=undefined||m.presets.sync!=undefined){
            this.schedule();return;
        }
        this.checkpoint(false);
    }
    function checkpoint(manual)
    {
        clearInterval(this.timer);this.timer=undefined;
        if(!this.available())return;
        var state={};
        if(this.call("checkpoint",state)){
            this.dirty=false;
            if(manual)this.menu.status(state.message?state.message:"Checkpoint saved");
        }else{
            // Do not retry a failing write every frame. Another edit or a
            // manual checkpoint can try again.
            this.menu.status(state.message?state.message:"Checkpoint unavailable");
        }
    }
    function stop(finished)
    {
        clearInterval(this.timer);this.timer=undefined;
        if(finished&&!this.stopped)this.call("finish",{});
        this.stopped=true;
    }
    function open()
    {
        var m=this.menu;
        if(m.disposed||m.modal!=undefined||m.pendingRace||m.presets.sync!=undefined||m.presets.application.pending!=undefined)return;
        if(!this.available()){if(m.mode==1)m.presetBrowser.showDetails();return;}
        m.endSliderDrag();m.flush();
        if(this.dirty)this.checkpoint(false);
        this.file=undefined;this.mask=0;this.repair=false;
        if(m.mode==1){
            // Use the visible preview target even if ReadPreset or the
            // independent race/sex decoder failed. Never use stale details.
            var v=m.presetBrowser.view;
            if(v!=undefined){
                if(v.settingsOpen())v.closeSettings();
                var entry=v.pending!=undefined?v.pending:v.target;
                if(entry!=undefined&&!entry.directory&&entry.path!=undefined)this.file={path:entry.path,name:entry.name};
            }
        }
        this.home();
    }
    function home()
    {
        var state={};var ok=this.call("status",state);
        var rows=[];var m=this.menu;
        if(m.mode==1){
            rows.push({name:"Choose parts to load",action:"parts",disabled:this.file==undefined});
            rows.push({name:"Check dependencies",action:"check",disabled:this.file==undefined});
            var d=m.presetBrowser.details;
            rows.push({name:"Preset details",action:"details",disabled:d==undefined||this.file==undefined||d.path!=this.file.path});
        }
        rows.push({name:"Undo appearance edit",action:"undo",display:ok?state.undo:"",disabled:!ok||!(state.undo>0)});
        rows.push({name:"Redo appearance edit",action:"redo",display:ok?state.redo:"",disabled:!ok||!(state.redo>0)});
        rows.push({name:"Save checkpoint",action:"save"});
        if(ok&&state.recovery){
            rows.push({name:"Recover unfinished edits",action:"recover"});
            rows.push({name:"Discard recovery",action:"discard"});
        }
        var title=m.mode==1?"Preset tools":"Appearance history";
        var message=this.file!=undefined?this.file.name:m.mode==1?"Highlight a preset to check it or choose parts.":"Checkpoints include face, body, Sculpt and paints.";
        if(!ok)message=state.message?state.message:"History unavailable";
        m.showList(title,rows,this,"choose",message);
    }
    function choose(row)
    {
        if(row.disabled)return;
        var action=row.action;
        if(action=="parts"){this.parts();return;}
        if(action=="check"){this.review(true);return;}
        if(action=="details"){
            this.menu.presetBrowser.showDetails();this.backTo("home");return;
        }
        if(action=="save"){this.menu.closeDialog(true);this.checkpoint(true);return;}
        if(action=="discard"||action=="recover"){
            var restore=action=="recover";
            this.menu.confirm(restore?"Recover edits?":"Discard recovery?",
                restore?"Restore the previous unfinished appearance on this character?":"Remove the unfinished checkpoint? This cannot be undone.",
                this,"confirmed",action);return;
        }
        if(action=="undo"||action=="redo"){
            this.menu.closeDialog(true);this.confirmed(action);
        }
    }
    function backTo(method)
    {
        this.menu.modal.cancelScope=this;this.menu.modal.cancelMethod=method;
    }
    function parts()
    {
        var count=0;var rows=[];
        for(var i=0;i<this.groups.length;i++){
            var bit=1<<i;var enabled=(this.mask&bit)!=0;if(enabled)count++;
            rows.push({name:this.groups[i],display:enabled?"Load":"Keep",bit:bit});
        }
        rows.unshift({name:"Review selection",display:count+" / "+this.groups.length,action:"review",disabled:count==0},
                     {name:count==this.groups.length?"Clear selection":"Select all",action:"all"},
                     {name:"Repair missing cosmetics",display:this.repair?"On":"Off",action:"repair"});
        this.menu.showList("Choose parts",rows,this,"toggle","Your race and sex stay the same.");
        this.backTo("home");
    }
    function toggle(row)
    {
        if(row.disabled)return;
        if(row.action=="review"){this.review(false);return;}
        var current=this.menu.modal;var index=current.selected;var offset=current.offset;
        for(var i=0;i<current.filtered.length;i++)if(current.filtered[i]==row)index=i;
        var filter=this.menu.ui.dialog.input.text;
        if(row.action=="all")this.mask=this.mask==2047?0:2047;
        else if(row.action=="repair")this.repair=!this.repair;
        else if(row.bit!=undefined)this.mask^=row.bit;
        this.parts();
        var m=this.menu.modal;
        if(filter!=""){this.menu.ui.dialog.input.text=filter;this.menu.filterDialog(filter);}
        m.selected=Math.max(0,Math.min(index,m.filtered.length-1));
        m.offset=Math.max(0,Math.min(offset,m.filtered.length-m.pageSize));this.menu.renderDialog();
    }
    function request()
    {
        return {path:this.file.path,mask:this.mask,repair:this.repair};
    }
    function review(checkOnly)
    {
        if(this.file==undefined||(!checkOnly&&this.mask==0))return;
        var data=checkOnly?{path:this.file.path}:this.request();
        var ok=this.call("inspect",data);var rows=[];
        if(!checkOnly&&ok&&data.allowed===true)rows.push({name:"Apply selected parts",action:"apply"});
        rows.push({name:checkOnly?"Choose parts to load":"Change selection",action:"parts"});
        if(data.issues!=undefined){
            for(var i=0;i<data.issues.length;i++)rows.push({name:String(data.issues[i]),issue:String(data.issues[i])});
        }
        if(!checkOnly){
            for(var j=0;j<this.groups.length;j++)if((this.mask&(1<<j))!=0)rows.push({name:this.groups[j],display:"Load",disabled:true});
        }
        var summary=data.message;
        if(!summary)summary=ok&&data.allowed?"No blocking issues found.":"Cannot load this selection.";
        this.menu.showList(checkOnly?"Preset check":"Review selection",rows,this,"reviewAction",summary);
        this.backTo(checkOnly?"home":"parts");
    }
    function reviewAction(row)
    {
        if(row.action=="parts"){this.parts();return;}
        if(row.issue!=undefined){this.menu.notice("Preset check",row.issue);return;}
        if(row.action!="apply"||this.mask==0)return;
        this.menu.confirm("Apply selected parts?",this.file.name+"\nYour race and sex stay the same."+
            (this.repair?"\nKeep current parts for missing cosmetics.":""),this,"confirmed","select");
    }
    function confirmed(action)
    {
        if(!this.available()||this.menu.disposed)return;
        if(action=="discard"){
            var state={};var ok=this.call("discard",state);
            this.menu.status(state.message?state.message:(ok?"Recovery discarded":"Could not discard recovery"));return;
        }
        var label=action=="select"?this.file.name:action=="recover"?"Recovery":action=="undo"?"Undo":"Redo";
        this.menu.presets.loadFile({name:label},action,action=="select"?this.request():{});
    }
}
