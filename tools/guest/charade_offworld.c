/* SPDX-License-Identifier: MIT
 * OFFWORLD: fictional 2019-era case archive. A downstream Charade example,
 * not an extension to the terminal protocol. All records are synthetic.
 * Fixed storage; state lives across tabs. Requires a 100x40 UTF-8 terminal.
 */
#define CHARADE_IMPLEMENTATION
#include "charade_compact_program.h"
#include "charade_components.h"
#define CHARADE_POSIX_IMPLEMENTATION
#include "charade_posix.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define W 100u
#define H 40u
#define N (W*H)
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define S(s) {s,sizeof(s)-1u}
#define TRY(call) do { charade_status st_=(call); if(st_!=CHARADE_OK)return st_; } while(0)

static charade_cell8 front[N], back[N];
static charade_style styles[512];
static charade_glyph_entry glyphs[2048];
static uint32_t ss[1024], gs[4096];
static uint64_t damage_words[128];
static char output[524288], input[1024], query[96], notes[2048];
static charade_msg events[64];
static charade_cmd commands[16];
static charade_timer timers[8];

static const charade_str tabs[] = {
    S("Operations"), S("Registry"), S("Case notes"), S("Archive"), S("Telemetry")
};
static const charade_list_item subjects[] = {
    {S("Roy Batty"), S("Nexus-6 / N6MAA10816"), 1, true},
    {S("Pris Stratton"), S("Nexus-6 / N6FAB21416"), 2, true},
    {S("Zhora Salome"), S("Nexus-6 / N6FAB61216"), 3, true},
    {S("Leon Kowalski"), S("Nexus-6 / N6MAC41717"), 4, true},
    {S("Rachael"), S("Tyrell / experimental"), 5, true},
    {S("J. F. Sebastian"), S("Bradbury / civilian"), 6, true},
    {S("Hannibal Chew"), S("Eye fabrication / civilian"), 7, true},
    {S("Gaff"), S("LAPD / liaison"), 8, true}
};
static size_t visible[COUNT(subjects)];
static const char *const dossiers[] = {
    "FILE 001 / N6MAA10816\nRoy Batty\nModel: Nexus-6\nArchive: off-world colony\nLast record: Bradbury district\n\nMemory audit incomplete.",
    "FILE 002 / N6FAB21416\nPris Stratton\nModel: Nexus-6\nArchive: off-world colony\nLast record: Bradbury district\n\nIdentity record incomplete.",
    "FILE 003 / N6FAB61216\nZhora Salome\nModel: Nexus-6\nArchive: entertainment district\n\nPhotographic record indexed.",
    "FILE 004 / N6MAC41717\nLeon Kowalski\nModel: Nexus-6\nArchive: Tyrell personnel\n\nInterview transcript available.",
    "FILE 005 / TYRELL\nRachael\nExperimental memory profile\n\nAccess: research archive.",
    "FILE 006 / BRADBURY\nJ. F. Sebastian\nCivilian / genetic designer\n\nCorrespondence archived.",
    "FILE 007 / CHINATOWN\nHannibal Chew\nCivilian / eye fabrication\n\nLaboratory notes archived.",
    "FILE 008 / LAPD\nGaff\nLiaison / city division\n\nOrigami inventory: unusual."
};
static const charade_table_column columns[] = {{S("ID"),7},{S("RECORD"),21},{S("SECTOR"),17},{S("STATE"),14}};
static const charade_str r1[]={S("001"),S("Batty / Nexus-6"),S("Bradbury"),S("Indexed")};
static const charade_str r2[]={S("002"),S("Pris / Nexus-6"),S("Bradbury"),S("Pending")};
static const charade_str r3[]={S("003"),S("Zhora / Nexus-6"),S("Animoid Row"),S("Indexed")};
static const charade_str r4[]={S("004"),S("Leon / Nexus-6"),S("Tyrell"),S("Review")};
static const charade_str r5[]={S("005"),S("Rachael / Tyrell"),S("Pyramid"),S("Restricted")};
static const charade_str r6[]={S("006"),S("Sebastian"),S("Bradbury"),S("Indexed")};
static const charade_str r7[]={S("007"),S("Chew"),S("Chinatown"),S("Indexed")};
static const charade_str r8[]={S("008"),S("Gaff"),S("Central"),S("Review")};
static const charade_table_row records[]={
    {r1,4,1},{r2,4,2},{r3,4,3},{r4,4,4},{r5,4,5},{r6,4,6},{r7,4,7},{r8,4,8}
};
static const charade_file_entry files[]={
    {S("esper_2019.txt"),1,false,false},
    {S("voight_kampff.txt"),2,false,false},
    {S("tyrell_manifest.txt"),3,false,false},
    {S("spinner_log.txt"),4,false,false},
    {S("bradbury_notes.txt"),5,false,false}
};
static const char *const documents[]={
    "ESPER / IMAGE ARCHIVE\nFrame 001: hotel room\nFrame 002: reflected corridor\nFrame 003: photograph reverse\n\nSource: synthetic demonstration.",
    "VOIGHT-KAMPFF / INTERVIEW ARCHIVE\nOptical sensor calibration: nominal\nRecord status: incomplete\n\nNo real biometric data.",
    "TYRELL / MANIFEST\nNexus-6 series\nOff-world shipment 2019-11\nArchive reconciliation pending.",
    "SPINNER / FLIGHT LOG\nSector 04 / rain / low visibility\nRoute: central to Bradbury\nNavigation record archived.",
    "BRADBURY / FIELD NOTES\nAtrium illumination: low\nElevator service: intermittent\nWeather ingress: persistent."
};
static const char log_text[]=
    "23:41:00  SYS  Archive channel online\n"
    "23:41:02  RX   Tyrell manifest received\n"
    "23:41:06  IDX  Esper image 001 indexed\n"
    "23:41:08  ENV  Rain / visibility 0.8 km\n"
    "23:41:11  NAV  Spinner telemetry received\n"
    "23:41:14  IDX  Esper image 002 indexed\n"
    "23:41:17  SYS  Archive integrity verified\n"
    "23:41:22  RX   Bradbury file received\n"
    "23:41:25  IDX  Registry cache refreshed\n"
    "23:41:29  ENV  Atmospheric pressure nominal\n"
    "23:41:33  NAV  Central air corridor open\n"
    "23:41:39  SYS  Memory archive synchronized\n"
    "23:41:43  IDX  Esper image 003 indexed\n"
    "23:41:48  SYS  Offline replay complete\n"
    "23:41:51  SYS  Awaiting operator input\n";
static const charade_key_binding bindings[]={
    {.codes={CHARADE_KEY_TAB},.code_count=1,.enabled=true,.help_key=S("Tab"),.help_description=S("next workspace")},
    {.codes={CHARADE_KEY_UP,CHARADE_KEY_DOWN},.code_count=2,.enabled=true,.help_key=S("Up/Down"),.help_description=S("navigate")},
    {.codes={CHARADE_KEY_ENTER},.code_count=1,.enabled=true,.help_key=S("Enter"),.help_description=S("open")},
    {.runes={'q'},.rune_count=1,.mods=CHARADE_MOD_CTRL,.enabled=true,.help_key=S("Ctrl-Q"),.help_description=S("shell")}
};

typedef struct model {
    charade_tabs nav;
    charade_spinner spinner;
    charade_progress progress;
    charade_timer_component countdown;
    charade_stopwatch watch;
    charade_table table;
    charade_paginator pages;
    charade_list registry;
    charade_textinput search;
    charade_textarea editor;
    charade_filepicker archive;
    charade_viewport preview, logs;
    charade_help help;
    uint64_t last_tick;
    bool have_tick, search_focus;
    size_t document;
    const char *notice;
} model;

static charade_style rgb(uint8_t r,uint8_t g,uint8_t b,uint8_t br,uint8_t bg,uint8_t bb)
{
    return charade_style_bg(charade_style_fg(charade_style_new(),charade_color_rgb(r,g,b)),
                            charade_color_rgb(br,bg,bb));
}
static charade_status text(charade_paint *p,uint32_t x,uint32_t y,const char *s,charade_style st)
{
    return charade_paint_text(p,x,y,s,strlen(s),st,NULL);
}
static charade_status panel(charade_paint *p,uint32_t x,uint32_t y,uint32_t w,uint32_t h,
                            const char *title,charade_style bg,charade_style label)
{
    TRY(charade_paint_fill(p,(charade_rect){x,y,w,h}," ",1,bg));
    return text(p,x+2u,y+1u,title,label);
}
static charade_status set_focus(model *m)
{
    TRY(charade_cursor_focus(&m->search.cursor,m->nav.active==1u && m->search_focus));
    return charade_cursor_focus(&m->editor.cursor,m->nav.active==2u);
}
static charade_status show_page(model *m)
{
    size_t first=m->pages.page*m->pages.per_page;
    size_t n=COUNT(records)-first;
    if(n>m->pages.per_page)n=m->pages.per_page;
    m->table.rows=records+first;
    m->table.row_count=n;
    m->table.selected=0;
    m->table.offset=0;
    return CHARADE_OK;
}
static charade_status init_model(model *m)
{
    TRY(charade_tabs_init(&m->nav,tabs,COUNT(tabs)));
    TRY(charade_spinner_default(&m->spinner));
    TRY(charade_progress_init(&m->progress,35));
    m->progress.gradient=true;
    m->progress.gradient_from=charade_color_rgb(255,106,213);
    m->progress.gradient_to=charade_color_rgb(148,208,255);
    TRY(charade_timer_component_init(&m->countdown,1,60000,100));
    TRY(charade_timer_component_start(&m->countdown));
    TRY(charade_stopwatch_init(&m->watch,1));
    TRY(charade_stopwatch_start(&m->watch));
    TRY(charade_paginator_init(&m->pages,COUNT(records),4));
    m->pages.style=CHARADE_PAGINATOR_NUMERIC;
    TRY(charade_table_init(&m->table,columns,COUNT(columns),records,4));
    m->table.height=5;
    TRY(charade_list_init(&m->registry,subjects,COUNT(subjects),visible,COUNT(visible)));
    m->registry.width=46; m->registry.height=16;
    TRY(charade_textinput_init(&m->search,query,sizeof query));
    m->search.width=46;
    m->search.prompt=(charade_str)S("Find: ");
    m->search.placeholder=(charade_str)S("name, model or sector");
    TRY(charade_textarea_init(&m->editor,notes,sizeof notes));
    m->editor.width=89; m->editor.height=20;
    static const char initial[]="CASE 2019-11 / ARCHIVE REVIEW\n\nRain continues over Los Angeles.\nCross-reference Esper photographs with the Tyrell manifest.\nVerify the origin of the implanted memories.\n\n[Operator notes are editable and remain in this session.]\n";
    TRY(charade_textarea_set(&m->editor,initial,sizeof initial-1u));
    TRY(charade_filepicker_init(&m->archive,files,COUNT(files)));
    m->archive.height=14;
    TRY(charade_viewport_init(&m->preview,52,16));
    TRY(charade_viewport_set_content(&m->preview,documents[0],strlen(documents[0])));
    TRY(charade_viewport_init(&m->logs,90,12));
    TRY(charade_viewport_set_content(&m->logs,log_text,sizeof log_text-1u));
    m->logs.mouse_wheel=true;
    TRY(charade_help_init(&m->help,bindings,COUNT(bindings)));
    m->help.width=96;
    m->notice="LOCAL REPLAY / no external connection";
    m->search_focus=true;
    return set_focus(m);
}
static charade_status start(void *ptr,charade_cmd_queue *q,void *ctx)
{
    (void)ptr;(void)ctx;
    return charade_cmd_push(q,charade_cmd_every(1,100));
}
static charade_status update(void *ptr,const charade_msg *msg,charade_cmd_queue *q,void *ctx)
{
    model *m=ptr;(void)ctx;
    if(msg->type==CHARADE_MSG_TICK){
        uint64_t now=msg->as.tick.time_ms;
        uint64_t dt=m->have_tick && now>=m->last_tick ? now-m->last_tick : 0;
        m->last_tick=now;m->have_tick=true;
        uint32_t animation_dt=dt>1000u?1000u:(uint32_t)dt;
        TRY(charade_spinner_step(&m->spinner,animation_dt));
        TRY(charade_timer_component_update(&m->countdown,msg));
        TRY(charade_stopwatch_update(&m->watch,msg));
        TRY(charade_progress_set(&m->progress,1.0-(double)m->countdown.remaining_ms/60000.0));
        TRY(charade_cursor_step(&m->search.cursor,animation_dt));
        return charade_cursor_step(&m->editor.cursor,animation_dt);
    }
    if(msg->type==CHARADE_MSG_KEY){
        if(charade_key_binding_matches(&bindings[3],msg) ||
           charade_key_is(msg,CHARADE_KEY_RUNE,'c',CHARADE_MOD_CTRL) ||
           msg->as.key.code==CHARADE_KEY_ESCAPE)
            return charade_cmd_push(q,charade_cmd_quit());
        if(charade_key_binding_matches(&bindings[0],msg)){
            TRY(charade_tabs_update(&m->nav,msg));return set_focus(m);
        }
    }
    if(msg->type==CHARADE_MSG_MOUSE && msg->as.mouse.kind==CHARADE_MOUSE_PRESS &&
       msg->as.mouse.y==3 && msg->as.mouse.x>=2){
        charade_msg relative=*msg;
        relative.as.mouse.x-=2;relative.as.mouse.y=0;
        TRY(charade_tabs_update(&m->nav,&relative));return set_focus(m);
    }
    switch(m->nav.active){
    case 0: {
        size_t old=m->pages.page;
        TRY(charade_paginator_update(&m->pages,msg));
        if(old!=m->pages.page)TRY(show_page(m));
        if(charade_key_is(msg,CHARADE_KEY_ENTER,0,0)){
            TRY(charade_textinput_clear(&m->search));
            TRY(charade_list_set_filter(&m->registry,"",0));
            m->registry.selected=(size_t)m->table.rows[m->table.selected].id-1u;
            m->search_focus=false;m->nav.active=1;return set_focus(m);
        }
        return charade_table_update(&m->table,msg);
    }
    case 1:
        if(charade_key_is(msg,CHARADE_KEY_ENTER,0,0)){
            m->search_focus=!m->search_focus;return set_focus(m);
        }
        if(!m->search_focus || charade_key_is(msg,CHARADE_KEY_UP,0,0) ||
           charade_key_is(msg,CHARADE_KEY_DOWN,0,0)){
            return charade_list_update(&m->registry,msg);
        }
        if(msg->type==CHARADE_MSG_KEY || msg->type==CHARADE_MSG_PASTE){
            char old_query[sizeof query];
            memcpy(old_query,m->search.buffer,m->search.len+1u);
            charade_status st=charade_textinput_update(&m->search,msg);
            if(st!=CHARADE_OK){m->notice=charade_status_string(st);return CHARADE_OK;}
            if(strcmp(old_query,m->search.buffer)!=0)
                return charade_list_set_filter(&m->registry,m->search.buffer,m->search.len);
            return CHARADE_OK;
        }
        return CHARADE_OK;
    case 2:
        if(charade_key_is(msg,CHARADE_KEY_RUNE,'s',CHARADE_MOD_CTRL)){
            m->notice="CASE NOTES / retained in memory (not saved to disk)";
            return CHARADE_OK;
        }
        if(msg->type==CHARADE_MSG_KEY || msg->type==CHARADE_MSG_PASTE){
            charade_status st=charade_textarea_update(&m->editor,msg);
            if(st!=CHARADE_OK)m->notice=charade_status_string(st);
        }
        return CHARADE_OK;
    case 3:
        TRY(charade_filepicker_update(&m->archive,msg));
        if(m->archive.activation_requested){
            const charade_file_entry *entry=NULL;
            m->archive.activation_requested=false;
            if(charade_filepicker_selected(&m->archive,&entry)==CHARADE_OK && entry &&
               entry->id>0 && entry->id<=COUNT(documents)){
                m->document=(size_t)entry->id-1u;
                TRY(charade_viewport_set_content(&m->preview,documents[m->document],strlen(documents[m->document])));
                TRY(charade_viewport_goto(&m->preview,false));
            }
        }
        if(charade_key_is(msg,CHARADE_KEY_PGUP,0,0)||charade_key_is(msg,CHARADE_KEY_PGDN,0,0))
            return charade_viewport_update(&m->preview,msg);
        return CHARADE_OK;
    case 4:
        if(charade_key_is(msg,CHARADE_KEY_RUNE,'r',0)){
            TRY(charade_timer_component_reset(&m->countdown,60000));
            TRY(charade_timer_component_start(&m->countdown));
            TRY(charade_stopwatch_reset(&m->watch));
            return CHARADE_OK;
        }
        return charade_viewport_update(&m->logs,msg);
    default:return CHARADE_ERR_STATE;
    }
}
static charade_status view(void *ptr,charade_paint *p,void *ctx)
{
    model *m=ptr;(void)ctx;
    charade_style base=rgb(231,224,240,38,35,52),card=rgb(231,224,240,48,43,65),
        accent=rgb(173,140,255,48,43,65),ice=rgb(148,208,255,48,43,65),
        muted=rgb(158,152,182,48,43,65),pink=rgb(255,106,213,48,43,65),
        bar=rgb(231,224,240,62,53,83),selected=rgb(38,35,52,173,140,255);
    TRY(charade_paint_fill(p,(charade_rect){0,0,W,H}," ",1,base));
    TRY(charade_paint_fill(p,(charade_rect){0,0,W,2}," ",1,bar));
    TRY(text(p,2,0,"OFFWORLD  /  CHARADE  /  LOS ANGELES 2019",bar));
    TRY(text(p,73,0,"SIMULATED ARCHIVE",bar));
    TRY(text(p,2,1,"LAPD DATA TERMINAL   //   TYRELL MEMORIES DIVISION",bar));
    m->nav.active_style=selected;m->nav.inactive_style=bar;
    TRY(charade_tabs_paint(&m->nav,p,2,3));
    switch(m->nav.active){
    case 0:
        TRY(panel(p,2,6,64,12,"OPERATIONS / CASE INDEX",card,accent));
        m->table.header_style=ice;m->table.row_style=card;m->table.selected_style=selected;
        TRY(charade_table_paint(&m->table,p,4,9));
        m->pages.active_style=accent;m->pages.inactive_style=muted;
        TRY(text(p,4,15,"PAGE",muted));TRY(charade_paginator_paint(&m->pages,p,10,15));
        TRY(text(p,24,15,"Left/Right: page   Enter: dossier",muted));
        TRY(panel(p,68,6,30,12,"SYSTEM / REPLAY",card,accent));
        m->spinner.style=pink;
        TRY(charade_spinner_paint(&m->spinner,p,70,9));
        TRY(text(p,73,9,m->countdown.timed_out?"INDEX COMPLETE":"ARCHIVE ONLINE",ice));
        TRY(text(p,70,12,"SESSION ELAPSED",muted));
        TRY(charade_stopwatch_paint(&m->watch,p,70,13));
        TRY(panel(p,2,20,96,15,"ESPER / ARCHIVE SYNCHRONIZATION",card,accent));
        m->progress.full_style=card;m->progress.empty_style=muted;m->progress.percent_style=ice;
        TRY(charade_progress_paint(&m->progress,p,4,23));
        TRY(text(p,4,26,"INDEX WINDOW REMAINING",muted));
        TRY(charade_timer_component_paint(&m->countdown,p,4,27));
        TRY(text(p,4,30,"Telemetry is a fixed offline replay. No remote database or biometric service.",card));
        TRY(text(p,4,32,"Rain in the city. Neon in the archives.",pink));
        break;
    case 1: {
        TRY(panel(p,2,6,50,29,"REGISTRY / SUBJECT SEARCH",card,accent));
        m->search.text_style=card;m->search.prompt_style=ice;m->search.placeholder_style=muted;
        m->search.cursor.style=selected;
        TRY(charade_textinput_paint(&m->search,p,4,9));
        m->registry.title_style=card;m->registry.description_style=muted;m->registry.selected_style=selected;
        TRY(charade_list_paint(&m->registry,p,4,12));
        TRY(text(p,4,32,m->search_focus?"Enter: focus records":"Enter: focus search",muted));
        TRY(panel(p,54,6,44,29,"DOSSIER / INDEXED RECORD",card,accent));
        const charade_list_item *item=NULL;
        if(charade_list_selected(&m->registry,&item)==CHARADE_OK && item && item->id>0 && item->id<=COUNT(dossiers))
            TRY(text(p,56,9,dossiers[item->id-1u],card));
        else TRY(text(p,56,9,"No matching records.",muted));
        break;
    }
    case 2:
        TRY(panel(p,2,6,96,29,"CASE NOTES / LOCAL EDITOR",card,accent));
        m->editor.text_style=card;m->editor.cursor.style=selected;
        TRY(charade_textarea_paint(&m->editor,p,4,9));
        TRY(text(p,4,32,"Ctrl-S: mark reviewed (session only). Tab: next workspace.",muted));
        break;
    case 3:
        TRY(panel(p,2,6,36,29,"ARCHIVE / FIXTURE FILES",card,accent));
        m->archive.directory_style=ice;m->archive.file_style=card;m->archive.selected_style=selected;
        TRY(charade_filepicker_paint(&m->archive,p,4,9));
        TRY(text(p,4,32,"Enter: open selected record",muted));
        TRY(panel(p,40,6,58,29,"ESPER / DOCUMENT VIEWER",card,accent));
        m->preview.style=card;TRY(charade_viewport_paint(&m->preview,p,42,9));
        break;
    case 4:
        TRY(panel(p,2,6,96,29,"TELEMETRY / OFFLINE EVENT STREAM",card,accent));
        m->logs.style=ice;TRY(charade_viewport_paint(&m->logs,p,4,9));
        TRY(text(p,4,24,"Up/Down or wheel: scroll     PgUp/PgDn: page     R: restart replay clock",muted));
        TRY(text(p,4,27,"SESSION ELAPSED",muted));TRY(charade_stopwatch_paint(&m->watch,p,25,27));
        TRY(text(p,4,29,"SYNC WINDOW",muted));TRY(charade_timer_component_paint(&m->countdown,p,25,29));
        break;
    default:return CHARADE_ERR_STATE;
    }
    TRY(text(p,2,36,m->notice,base));
    m->help.key_style=selected;m->help.description_style=base;m->help.separator_style=base;
    TRY(charade_help_paint(&m->help,p,2,38));
    return CHARADE_OK;
}
static charade_status run(charade_posix_terminal *term)
{
    uint32_t w,h;
    TRY(charade_posix_window_size(term,&w,&h));
    if(w<W || h<H)return CHARADE_ERR_BOUNDS;
    model m={0};
    TRY(init_model(&m));
    charade_compact pool;charade_damage damage;
    charade_compact_screen screen;charade_compact_program program;
    charade_program_config cfg={0};
    TRY(charade_compact_init(&pool,styles,COUNT(styles),ss,COUNT(ss),glyphs,COUNT(glyphs),gs,COUNT(gs)));
    if(!charade_damage_init(&damage,W,H,damage_words,COUNT(damage_words)))return CHARADE_ERR_CAPACITY;
    cfg.model=&m;cfg.init=start;cfg.update=update;cfg.backend=charade_posix_backend(term);
    cfg.caps=term->caps;cfg.caps.mouse=true;
    cfg.events=events;cfg.event_cap=COUNT(events);
    cfg.commands=commands;cfg.command_cap=COUNT(commands);
    cfg.timers=timers;cfg.timer_cap=COUNT(timers);
    cfg.read_buffer=input;cfg.read_cap=sizeof input;
    TRY(charade_compact_screen_init(&screen,&pool,front,N,back,N,W,H,0,&damage,output,sizeof output,cfg.caps,cfg.backend.write,cfg.backend.ctx));
    TRY(charade_compact_screen_set_cursor(&screen,0,0,false,CHARADE_CURSOR_BLOCK));
    TRY(charade_compact_program_init(&program,&cfg,&screen,view,true));
    return charade_program_run(&program.loop);
}
/* Exercise the real model and paint path without a PTY or browser. */
static charade_status self_test(void)
{
    model m={0};
    charade_compact pool;
    charade_compact_canvas canvas;
    charade_paint paint;
    charade_msg msg={0};
    TRY(init_model(&m));
    TRY(charade_compact_init(&pool,styles,COUNT(styles),ss,COUNT(ss),glyphs,COUNT(glyphs),gs,COUNT(gs)));
    TRY(charade_compact_canvas_init(&canvas,&pool,back,N,W,H,0));
    TRY(charade_paint_init(&paint,&canvas));
    TRY(view(&m,&paint,NULL));
    msg.type=CHARADE_MSG_KEY;
    msg.as.key.code=CHARADE_KEY_RIGHT;
    TRY(update(&m,&msg,NULL,NULL));
    if(m.pages.page!=1u||m.table.rows[0].id!=5u)return CHARADE_ERR_STATE;
    msg.as.key.code=CHARADE_KEY_TAB;
    TRY(update(&m,&msg,NULL,NULL));
    if(m.nav.active!=1u)return CHARADE_ERR_STATE;
    static const char name[]="Rachael";
    msg.as.key.code=CHARADE_KEY_RUNE;
    for(size_t i=0;i<sizeof name-1u;++i){
        msg.as.key.rune=(uint32_t)(unsigned char)name[i];
        TRY(update(&m,&msg,NULL,NULL));
    }
    if(m.registry.visible_count!=1u||m.registry.selected!=4u)return CHARADE_ERR_STATE;
    TRY(view(&m,&paint,NULL));
    msg.as.key.code=CHARADE_KEY_TAB;msg.as.key.rune=0;
    TRY(update(&m,&msg,NULL,NULL));
    if(m.nav.active!=2u)return CHARADE_ERR_STATE;
    size_t previous=m.editor.len;
    msg.as.key.code=CHARADE_KEY_RUNE;msg.as.key.rune='X';
    TRY(update(&m,&msg,NULL,NULL));
    if(m.editor.len!=previous+1u)return CHARADE_ERR_STATE;
    TRY(view(&m,&paint,NULL));
    msg.as.key.code=CHARADE_KEY_TAB;msg.as.key.rune=0;
    TRY(update(&m,&msg,NULL,NULL));
    msg.as.key.code=CHARADE_KEY_DOWN;
    TRY(update(&m,&msg,NULL,NULL));
    msg.as.key.code=CHARADE_KEY_ENTER;
    TRY(update(&m,&msg,NULL,NULL));
    if(m.document!=1u)return CHARADE_ERR_STATE;
    TRY(view(&m,&paint,NULL));
    msg.as.key.code=CHARADE_KEY_TAB;
    TRY(update(&m,&msg,NULL,NULL));
    msg.as.key.code=CHARADE_KEY_END;
    TRY(update(&m,&msg,NULL,NULL));
    if(m.nav.active!=4u||m.logs.y_offset==0u)return CHARADE_ERR_STATE;
    TRY(view(&m,&paint,NULL));
    memset(&msg,0,sizeof msg);
    msg.type=CHARADE_MSG_TICK;msg.as.tick.id=1;msg.as.tick.time_ms=1000;
    TRY(update(&m,&msg,NULL,NULL));
    msg.as.tick.time_ms=2000;
    TRY(update(&m,&msg,NULL,NULL));
    if(m.watch.elapsed_ms!=1000u||m.countdown.remaining_ms!=59000u)return CHARADE_ERR_STATE;
    return CHARADE_OK;
}
int main(int argc,char **argv)
{
    if(argc==2 && strcmp(argv[1],"--self-test")==0){
        charade_status st=self_test();
        if(st!=CHARADE_OK)fprintf(stderr,"OFFWORLD self-test: %s\n",charade_status_string(st));
        else puts("PASS: OFFWORLD model, navigation and five compact views");
        return st==CHARADE_OK?0:1;
    }
    charade_posix_terminal term;
    charade_status st=charade_posix_init(&term,STDIN_FILENO,STDOUT_FILENO,true);
    if(st==CHARADE_OK){
        st=run(&term);
        charade_status restored=charade_posix_restore(&term);
        if(st==CHARADE_OK)st=restored;
    }
    if(st!=CHARADE_OK)fprintf(stderr,"charade_offworld: %s (requires 100x40 terminal)\n",charade_status_string(st));
    return st==CHARADE_OK?0:1;
}
