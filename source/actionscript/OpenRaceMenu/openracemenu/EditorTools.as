// The backend owns the snapshots. The movie keeps only the user's selection
// and one pending edit signal, never a second copy of the character.
class openracemenu.EditorTools
{
    var menu;var bridge;var file;var mask;var repair;var groups;
    var timer;var dirty;var warned;var stopped;
    var blendSupported;var blend;var blendGroups;var blendMask;var amount;
    var layerData;var layerIndex;var projectsSupported;var lookFile;var firstNameNumber;

    function EditorTools(owner)
    {
        this.menu=owner;this.bridge=owner.bridge;
        this.firstNameNumber={};
        this.groups=["Face and custom sliders","Hair and facial hair","Eyes and brows","Nose","Lips",
                     "Makeup and face tints","Sculpt","Body","Overlays","Skin","Transforms"];
        this.blendMask=1|4|8|16|64|128;
        this.blendGroups=["Face sliders","","Eye sliders","Nose sliders","Lip sliders","","Sculpt offsets","Weight and body morphs"];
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
        this.file=undefined;this.mask=0;this.repair=false;this.blend=100;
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
        this.blendSupported=ok&&state.blendSupported===true;
        if(!this.blendSupported)this.blend=100;
        if(m.mode==1){
            rows.push({name:"Choose parts to load",action:"parts",disabled:this.file==undefined});
            rows.push({name:"Check dependencies",action:"check",disabled:this.file==undefined});
            var d=m.presetBrowser.details;
            rows.push({name:"Preset details",action:"details",disabled:d==undefined||this.file==undefined||d.path!=this.file.path});
        }
        rows.push({name:"Undo appearance edit",action:"undo",display:ok?state.undo:"",disabled:!ok||!(state.undo>0)});
        rows.push({name:"Redo appearance edit",action:"redo",display:ok?state.redo:"",disabled:!ok||!(state.redo>0)});
        if(ok&&state.compareSupported===true)rows.push({name:"Compare A / B",action:"compare"});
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
        if(action=="compare"){this.compare();return;}
        if(action=="check"){this.review(true);return;}
        if(action=="details"){
            this.menu.presetBrowser.showDetails();this.backTo("home");return;
        }
        if(action=="save"){this.menu.closeDialog(true);this.checkpoint(true);return;}
        if(action=="discard"||action=="recover"){
            var restore=action=="recover";
            this.menu.closeDialog(true);
            this.menu.confirm(restore?"Recover edits?":"Discard recovery?",
                restore?"Restore the previous unfinished appearance on this character?":"Remove the unfinished checkpoint? This cannot be undone.",
                this,"confirmed",action);this.backTo("home");return;
        }
        if(action=="undo"||action=="redo"){
            this.menu.closeDialog(true);this.confirmed(action);
        }
    }
    function backTo(method)
    {
        if(this.menu.modal==undefined)return;
        this.menu.modal.cancelScope=this;this.menu.modal.cancelMethod=method;
    }
    function compare(focusSlot)
    {
        var state={};
        if(!this.call("status",state)||state.compareSupported!==true){
            this.home();this.menu.status(state.message?state.message:"Comparison unavailable");return;
        }
        var rows=[];var selected=0;
        for(var i=0;i<2;i++){
            var slot=i==0?"A":"B";var filled=i==0?state.hasA:state.hasB;
            if(focusSlot==slot&&filled)selected=rows.length;
            rows.push({name:"Show "+slot,action:"recall"+slot,disabled:!filled,display:filled?"":"Empty"});
            rows.push({name:filled?"Replace "+slot:"Store current look in "+slot,action:"store"+slot,replace:filled,slot:slot});
            if(state.looksSupported===true)rows.push({name:"Save "+slot+" as...",action:"save"+slot,slot:slot,disabled:!filled});
        }
        if(state.looksSupported===true)rows.push({name:"Saved looks",action:"looks"});
        this.menu.showList("Compare A / B",rows,this,"compareAction",state.looksSupported===true?
            "Save a slot to keep it between sessions. Show applies a look with Undo.":
            "Slots clear when you leave the editor or change race or sex. Show applies a look with Undo.");
        this.backTo("home");
        if(selected>0){this.menu.modal.selected=selected;this.menu.renderDialog();}
    }
    function compareAction(row)
    {
        if(row.disabled)return;
        if(row.action=="looks"){this.savedLooks();return;}
        if(row.action=="saveA"||row.action=="saveB"){this.nameDocument(row);return;}
        this.menu.closeDialog(true);
        if(row.replace){
            this.menu.confirm("Replace "+row.slot+"?","Replace this session's saved look with your current appearance?",this,"storeLook",row.action);
            this.backTo("compare");return;
        }
        if(row.slot!=undefined){this.storeLook(row.action);return;}
        this.menu.presets.loadFile({name:row.name},row.action,{});
    }
    function storeLook(action)
    {
        var state={};var ok=this.call(action,state);
        this.compare();this.menu.status(state.message?state.message:(ok?"Look stored":"Could not store this look"));
    }
    // Only the native backend knows document folders and extensions. Use
    // its list for suggestions, then let it check for collisions on write.
    function documentNames(project)
    {
        var data={};
        if(project){
            if(!this.layerCommand("listProjects",undefined,undefined,data))return;
        }else if(!this.call("listLooks",data)){
            this.menu.status(data.message?data.message:"Could not list saved looks");return;
        }
        if(data.names==undefined){this.menu.status("Saved files unavailable");return;}
        return data.names;
    }
    function nameDocument(row)
    {
        var project=row.action=="saveProject";
        var names=this.documentNames(project);if(names==undefined)return;
        var used={};
        for(var i=0;i<names.length;i++)used["file_"+String(names[i]).toLowerCase()]=true;
        var prefix=project?"Project ":"Look "+row.slot+" ";
        var first=this.firstNameNumber[prefix];if(first==undefined)first=1;
        var name;var n;
        for(n=first;n<=first+names.length;n++){
            name=prefix+(n<10?"0":"")+n;
            if(!used["file_"+name.toLowerCase()])break;
        }
        this.menu.closeDialog(true);
        var request={action:row.action,project:project,parent:project?"layerList":"compare",title:project?"Save Sculpt project":"Save look "+row.slot,
                     prefix:prefix,suggestion:name,next:n+1};
        this.inputName(name,request);
    }
    function inputName(name,request)
    {
        this.menu.inputDialog(request.title,name,this,"saveNamed",request,48);
        this.backTo(request.parent);
    }
    function saveNamed(name,request)
    {
        if(name.length>48||name.charAt(0)==" "||!this.menu.presets.validName(name)){
            this.inputName(name,request);this.menu.status("Use 1 to 48 characters and a valid filename.");return;
        }
        request.fileName=name;this.saveDocument(request,false);
    }
    function overwriteDocument(request){this.saveDocument(request,true);}
    function saveDocument(request,overwrite)
    {
        var data={fileName:request.fileName};
        if(overwrite)data.overwrite=true;
        var ok=request.project?this.layerCommand("saveProject",undefined,undefined,data):this.call(request.action,data);
        if(ok&&data.exists===true&&!overwrite){
            this.menu.confirm(request.project?"Overwrite project?":"Overwrite look?",
                "Replace the saved file "+request.fileName+"?",this,"overwriteDocument",request);
            this.backTo(request.parent);return;
        }
        // A different race or sex can already own a suggested name, even
        // though its file is absent from this character's list. Let a
        // controller user retry with the next number without typing.
        if(!ok&&request.fileName==request.suggestion)this.firstNameNumber[request.prefix]=request.next;
        this[request.parent]();
        if(ok)this.menu.status("Saved "+request.fileName);
        else if(!request.project)this.menu.status(data.message?data.message:"Could not save this look");
    }
    function savedLooks(){this.documents(false);}
    function savedProjects(){this.documents(true);}
    function documents(project)
    {
        var names=this.documentNames(project);if(names==undefined)return;
        var rows=[];
        for(var i=0;i<names.length;i++)rows.push({name:String(names[i]),fileName:String(names[i])});
        if(rows.length==0)rows.push({name:"No files for this race and sex",disabled:true});
        this.menu.showList(project?"Sculpt projects":"Saved looks",rows,this,project?"chooseProject":"chooseLook",
            project?"Choose a project for the current race and sex. The head must also match.":
                    "Choose a look for the current race and sex, then load it into A or B.");
        this.backTo(project?"layerList":"compare");
    }
    function chooseLook(row){this.lookFile=row.fileName;this.lookSlots();}
    function lookSlots()
    {
        var state={};
        if(!this.call("status",state)||state.looksSupported!==true){
            this.menu.status(state.message?state.message:"Saved looks unavailable");return;
        }
        var rows=[];
        for(var i=0;i<2;i++){
            var slot=i==0?"A":"B";var filled=i==0?state.hasA:state.hasB;
            rows.push({name:"Load into "+slot,action:"load"+slot,slot:slot,replace:filled,display:filled?"Replace":"Empty",fileName:this.lookFile});
        }
        this.menu.showList(this.lookFile,rows,this,"chooseSlot","Load into a slot first. Choose Show to apply it.");
        this.backTo("savedLooks");
    }
    function chooseSlot(row)
    {
        this.menu.closeDialog(true);
        if(!row.replace){this.loadLook(row);return;}
        this.menu.confirm("Replace "+row.slot+"?","Load "+row.fileName+" into "+row.slot+"? The current slot will be replaced.",this,"loadLook",row);
        this.backTo("lookSlots");
    }
    function loadLook(row)
    {
        var data={fileName:row.fileName};
        if(!this.call(row.action,data)){
            this.compare();this.menu.status(data.message?data.message:"Could not load this look");return;
        }
        this.compare(row.slot);
        this.menu.status("Loaded "+row.fileName+" into "+row.slot+". Choose Show "+row.slot+" to apply it.");
    }
    function chooseProject(row)
    {
        this.menu.closeDialog(true);
        this.menu.confirm("Load Sculpt project?",row.fileName+" will replace all current Sculpt edits, masks and layers on this head and clear stroke undo.",
            this,"loadProject",row.fileName);
        this.backTo("savedProjects");
    }
    function loadProject(fileName)
    {
        var ok=this.layerCommand("loadProject",undefined,undefined,{fileName:fileName});
        if(ok){
            var meshes=this.bridge.nativeCall("GetMeshes",[]);
            if(meshes!=undefined)this.menu.sculpt.meshes=meshes;
        }
        this.layerList();
        if(ok)this.menu.status("Loaded "+fileName);
    }
    // Share the percentage picker between the two tools. Only commit an
    // amount on Select, so Back can always leave the original value alone.
    function percentage(title,value,min,method,cancel)
    {
        this.amount={value:value,min:min,method:method};
        var rows=[{name:"Use this amount",display:value+"%",action:"use"},
                  {name:"Decrease by 1%",action:"less",delta:-1},{name:"Increase by 1%",action:"more",delta:1}];
        for(var n=min==0?0:25;n<=100;n+=25)rows.push({name:"Set to "+n+"%",amount:n});
        this.menu.showList(title,rows,this,"chooseAmount","Left / right adjusts the amount. Back cancels.");
        this.backTo(cancel);
    }
    function adjustAmount(delta)
    {
        var a=this.amount;
        a.value=Math.max(a.min,Math.min(100,a.value+delta));
        this.menu.modal.items[0].display=a.value+"%";
        this.menu.renderDialog();
    }
    function chooseAmount(row)
    {
        if(row.delta!=undefined){this.adjustAmount(row.delta);return;}
        var a=this.amount;
        this[a.method](row.amount==undefined?a.value:row.amount);
    }
    function setBlend(value){this.blend=value;this.parts();}
    // Keep the user's choices for full imports intact while the list is
    // narrowed to the numeric groups supported by the native blend.
    function allowedMask(){return this.blend<100?this.blendMask:2047;}
    function selectedMask(){return this.mask&this.allowedMask();}
    function groupName(i){return this.blend<100?this.blendGroups[i]:this.groups[i];}
    function parts()
    {
        var count=0;var rows=[];var allowed=this.allowedMask();
        for(var i=0;i<this.groups.length;i++){
            var bit=1<<i;if(!(allowed&bit))continue;
            var enabled=(this.mask&bit)!=0;if(enabled)count++;
            rows.push({name:this.groupName(i),display:enabled?(this.blend<100?this.blend+"%":"Load"):"Keep",bit:bit});
        }
        var total=rows.length;
        if(this.blend==100)rows.unshift({name:"Repair missing cosmetics",display:this.repair?"On":"Off",action:"repair"});
        if(this.blendSupported)rows.unshift({name:"Preset strength",display:this.blend+"%",action:"strength"});
        rows.unshift({name:"Review selection",display:count+" / "+total,action:"review",disabled:count==0},
                     {name:count==total?"Clear selection":"Select all",action:"all"});
        this.menu.showList("Choose parts",rows,this,"toggle",this.blend<100?
            "Only numeric shapes blend. Use 100% for custom face sliders, head parts and cosmetics.":"Your race and sex stay the same.");
        this.backTo("home");
    }
    function toggle(row)
    {
        if(row.disabled)return;
        if(row.action=="review"){this.review(false);return;}
        if(row.action=="strength"){this.percentage("Preset strength",this.blend,1,"setBlend","parts");return;}
        var current=this.menu.modal;var index=current.selected;var offset=current.offset;
        for(var i=0;i<current.filtered.length;i++)if(current.filtered[i]==row)index=i;
        var filter=this.menu.ui.dialog.input.text;
        if(row.action=="all"){
            var allowed=this.allowedMask();
            this.mask=this.selectedMask()==allowed?this.mask&~allowed:this.mask|allowed;
        }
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
        var data={path:this.file.path,mask:this.selectedMask(),repair:this.blend==100&&this.repair};
        if(this.blendSupported)data.blend=this.blend;
        return data;
    }
    function review(checkOnly)
    {
        if(this.file==undefined||(!checkOnly&&this.selectedMask()==0))return;
        var data=checkOnly?{path:this.file.path}:this.request();
        var ok=this.call("inspect",data);var rows=[];
        if(!checkOnly&&ok&&data.allowed===true)rows.push({name:"Apply selected parts",action:"apply",display:this.blendSupported?this.blend+"%":""});
        rows.push({name:checkOnly?"Choose parts to load":"Change selection",action:"parts"});
        if(data.issues!=undefined){
            for(var i=0;i<data.issues.length;i++)rows.push({name:String(data.issues[i]),issue:String(data.issues[i])});
        }
        if(!checkOnly){
            for(var j=0;j<this.groups.length;j++)if((this.selectedMask()&(1<<j))!=0)rows.push({name:this.groupName(j),display:this.blend<100?"Blend":"Load",disabled:true});
        }
        var summary=data.message;
        if(!summary)summary=ok&&data.allowed?"No blocking issues found.":"Cannot load this selection.";
        this.menu.showList(checkOnly?"Preset check":"Review selection",rows,this,"reviewAction",summary);
        this.backTo(checkOnly?"home":"parts");
    }
    function checkAgain(){this.review(true);}
    function reviewAgain(){this.review(false);}
    function reviewAction(row)
    {
        if(row.action=="parts"){this.parts();return;}
        if(row.issue!=undefined){
            var method=this.menu.modal.cancelMethod=="home"?"checkAgain":"reviewAgain";
            this.menu.closeDialog(true);
            this.menu.confirm("Preset check",row.issue,this,method,undefined,true);this.backTo(method);return;
        }
        if(row.action!="apply"||this.selectedMask()==0)return;
        this.menu.closeDialog(true);
        this.menu.confirm("Apply selected parts?",this.file.name+(this.blendSupported?"\n"+this.blend+"% strength":"")+
            "\nYour race and sex stay the same."+(this.blend<100?"\nOnly selected numeric shapes will blend.":
            this.repair?"\nKeep current parts for missing cosmetics.":""),this,"confirmed","select");
        this.backTo("reviewAgain");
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
    // Layer metadata lives only as long as the native morph editor. Never
    // use the preset loader here, since that would release the editor.
    function beginLayers()
    {
        this.layerData=undefined;
        var state={};
        var ok=this.call("status",state);
        this.projectsSupported=ok&&state.projectsSupported===true;
        return ok&&state.layersSupported===true;
    }
    function layerCommand(command,index,value,data)
    {
        var s=this.menu.sculpt;
        if(!s.active||!s.layersEnabled||this.menu.disposed)return false;
        s.endGesture();
        if(data==undefined)data={};
        data.command=command;
        if(index!=undefined)data.index=index;
        if(value!=undefined)data.value=value;
        if(!this.call("layers",data)||data.layers==undefined||data.layers[data.active]==undefined){
            this.menu.status(data.error?data.error:data.message?data.message:"Sculpt layers unavailable");return false;
        }
        this.layerData=data;
        if(data.resetHistory){s.history=[];s.historyIndex=-1;}
        if(command=="loadProject"||(data.resetHistory&&(command=="visible"||command=="opacity"||command=="delete")))this.changed();
        return true;
    }
    function canSculpt()
    {
        var data=this.layerData;
        if(data==undefined)return true;
        var layer=data.layers[data.active];
        if(layer.visible&&layer.opacity==100)return true;
        this.menu.status("Choose a visible layer at 100% in History and layers to edit geometry.");
        return false;
    }
    function historyList(){this.menu.sculpt.showHistory();}
    function layers()
    {
        if(!this.layerCommand("list"))return;
        this.layerList();
    }
    function layerList()
    {
        var data=this.layerData;
        var rows=[{name:"Add layer",action:"add",display:data.layers.length+" / "+data.limit,disabled:data.layers.length>=data.limit}];
        if(this.projectsSupported)rows.push({name:"Save project as...",action:"saveProject"},{name:"Open project",action:"projects"});
        for(var i=0;i<data.layers.length;i++){
            var l=data.layers[i];
            rows.push({name:l.name+(i==data.active?" (active)":""),index:i,display:l.visible?l.opacity+"%":"Hidden"});
        }
        this.menu.showList("Sculpt layers",rows,this,"chooseLayer",this.projectsSupported?
            "Save a project to keep layers between sessions. Changing layers resets stroke history.":
            "Layers last for this Sculpt session. Leaving for Sliders keeps the combined result. Changing layers resets stroke history.");
        this.backTo("historyList");
    }
    function chooseLayer(row)
    {
        if(row.disabled)return;
        if(row.action=="saveProject"){this.nameDocument(row);return;}
        if(row.action=="projects"){this.savedProjects();return;}
        if(row.action=="add"){this.activateLayer("add");return;}
        this.layerIndex=row.index;this.editLayer();
    }
    function activateLayer(command,index)
    {
        if(!this.layerCommand(command,index))return;
        this.menu.closeDialog(true);
        if(this.canSculpt())this.menu.status("Editing "+this.layerData.layers[this.layerData.active].name);
    }
    function editLayer()
    {
        var index=this.layerIndex;var data=this.layerData;var l=data.layers[index];
        var rows=[{name:index==data.active?"Active layer":"Make active",action:"select",disabled:index==data.active},
                  {name:"Visible",action:"visible",display:l.visible?"On":"Off"},
                  {name:"Opacity",action:"opacity",display:l.opacity+"%"},
                  {name:"Delete layer",action:"delete",disabled:data.layers.length<=1}];
        this.menu.showList(l.name,rows,this,"layerAction",
            "Sculpt, clear or import on a visible active layer at 100%. Adjust opacity to blend.");
        this.backTo("layerList");
    }
    function layerAction(row)
    {
        if(row.disabled)return;
        var i=this.layerIndex;var l=this.layerData.layers[i];
        if(row.action=="select"){this.activateLayer("select",i);return;}
        if(row.action=="opacity"){this.percentage("Layer opacity",l.opacity,0,"setOpacity","editLayer");return;}
        if(row.action=="visible"){if(this.layerCommand("visible",i,!l.visible))this.editLayer();return;}
        if(row.action=="delete"){
            this.menu.closeDialog(true);
            this.menu.confirm("Delete layer?","Delete "+l.name+" and its edits? This resets stroke history.",this,"deleteLayer",i);
            this.backTo("editLayer");
        }
    }
    function setOpacity(value){if(this.layerCommand("opacity",this.layerIndex,value))this.editLayer();}
    function deleteLayer(index)
    {
        if(this.layerCommand("delete",index))this.layerList();else this.editLayer();
    }
}
