#include "pch.h"
#include "chat-docks.h"
#include "browser-panel.hpp"
#include "json.hpp"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QRegularExpression>
#include <QMenu>
#include <QDialog>
#include <QSlider>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QElapsedTimer>
#include <QPointer>
#include <QTextBrowser>
#include <QScrollBar>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QScreen>
#include <QGuiApplication>
#include <QActionGroup>
#include <algorithm>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QIcon>
#include <cmath>
#include <fstream>
#include <Windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")

namespace obslink {

static QCef* g_cef = nullptr;
static bool g_loaded = false;

// roue dentee dessinee (la police ne contient pas toujours le symbole) ; couleur = texte des boutons du theme
static QIcon GearIcon(const QColor& col)
{
    const int S = 48; // 24 px a l'echelle 2
    QPixmap pm(S, S);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double c = S / 2.0, ro = 21.0, ri = 15.5, hole = 6.5;
    const int teeth = 8;
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (int i = 0; i < teeth; i++) {
        double a = i * 2 * M_PI / teeth, w1 = M_PI / teeth * 0.52, w2 = M_PI / teeth * 0.36;
        QPointF pts[4] = {
            {c + ri * std::cos(a - w1), c + ri * std::sin(a - w1)}, {c + ro * std::cos(a - w2), c + ro * std::sin(a - w2)},
            {c + ro * std::cos(a + w2), c + ro * std::sin(a + w2)}, {c + ri * std::cos(a + w1), c + ri * std::sin(a + w1)}};
        QPainterPath t;
        t.addPolygon(QPolygonF(QVector<QPointF>(pts, pts + 4)));
        t.closeSubpath();
        path = path.united(t);
    }
    QPainterPath body;
    body.addEllipse(QPointF(c, c), ri + 0.5, ri + 0.5);
    path = path.united(body);
    QPainterPath h;
    h.addEllipse(QPointF(c, c), hole, hole);
    path = path.subtracted(h);
    p.setPen(Qt::NoPen);
    // fillPath : setBrush() est inline dans Qt 6.11 et importe des symboles absents des Qt anciens (OBS < 30)
    p.fillPath(path, QBrush(col));
    p.end();
    return QIcon(pm);
}

static std::string ConfigFile()
{
    char dir[512];
    if (os_get_config_path(dir, sizeof(dir), "obs-studio/plugin_config/OBSLink") <= 0)
        return std::string();
    os_mkdirs(dir);
    return std::string(dir) + "/chat.json";
}

static nlohmann::json ReadConfig()
{
    try {
        std::string f = ConfigFile();
        if (f.empty()) return nlohmann::json::object();
        std::ifstream in(f);
        if (!in) return nlohmann::json::object();
        auto j = nlohmann::json::parse(in, nullptr, false);
        return j.is_object() ? j : nlohmann::json::object();
    } catch (...) { return nlohmann::json::object(); }
}

static void WriteConfig(const nlohmann::json& j)
{
    try {
        std::string f = ConfigFile();
        if (f.empty()) return;
        std::ofstream out(f, std::ios::trunc);
        out << j.dump(2);
    } catch (...) {}
}

struct SoundCfg {
    bool enabled = false;
    std::string file = "C:/Windows/Media/Windows Notify Messaging.wav";
    int volume = 60; // 0..100
    bool dark = true; // mode sombre des pages de chat
    int slow = 1;     // defilement du chat : 1 = normal, 2..6 = N fois moins vite, 0 = arret (l'utilisateur fait defiler)
};

// Script injecte dans la page : detecte les nouveaux messages et change le titre
// de la page (document.title = OBSLINK-MSG-n) ; le plugin reagit au changement de titre.
static const char* kWatchScript = R"JS(
(function(){
 if (window.__obslinkWatch) return; window.__obslinkWatch = 1;
 var n = 0, t0 = Date.now();
 var sel = 'yt-live-chat-text-message-renderer,yt-live-chat-paid-message-renderer,yt-live-chat-membership-item-renderer,'
         + '[data-chat-entry],[data-a-target="chat-line-message"],.chat-line__message,.chat-entry,'
         + '[class*="chat-entry"],[class*="chat-message"],[class*="chatroom-message"],[class*="message-item"],[data-testid*="message"],[id^="message"],div[data-index][class*="inset-x-0"]';
 // un meme message (texte deja vu) ne sonne qu'une fois : les listes virtuelles redessinent des lignes deja affichees
 var recent = {}, order = [];
 // memoire conservee entre deux chargements de la page (la page kick se recharge et reaffiche son historique)
 try { order = JSON.parse(localStorage.getItem('obslink_recent') || '[]').slice(-400); order.forEach(function(x){ recent[x] = 1; }); } catch (e) { order = []; }
 function check(el){
   var tx = (el.textContent || '').replace(/\s+/g, ' ').trim();
   // Twitch : chaque ligne est un element unique (la meme phrase peut etre ecrite deux fois) ; on memorise l'element, pas le texte
   // Twitch : une vraie ligne contient « pseudo: texte » ; on ignore les bandeaux (ex. « Nouveautés »)
   if (isTw && tx.indexOf(':') < 1) return;
   if (!isKick) { if (tx.length < 2 || el.__obl) return; el.__obl = 1; track(el, tx); n++; document.title = 'OBSLINK-MSG-' + n + '|' + tx.slice(0, 100); return; }
   // kick : un meme texte ne re-sonne qu'apres 8 s (les lignes redessinees par la liste virtuelle ne sonnent pas)
   if (tx.length < 2 || recent[tx] === 1 || (recent[tx] && Date.now() - recent[tx] < 2000)) return;
   // kick : une vraie ligne contient Â« pseudo: texte Â» ; on ignore les bandeaux de l'interface (ex. Â« Nouveaux messages Â»)
   if (isKick && (tx.indexOf(':') < 1 || /^(Nouveaux? messages?|New messages?)/i.test(tx))) return;
   // kick affiche l'heure (HH:MM) devant chaque ligne : un message de plus de ~75 s est de l'historique
   var hm = tx.match(/^(\d{2}):(\d{2})/);
   if (isKick && hm) {
     var d = new Date(), age = (d.getHours() * 3600 + d.getMinutes() * 60 + d.getSeconds()) - (parseInt(hm[1], 10) * 3600 + parseInt(hm[2], 10) * 60);
     if (age < 0) age += 86400;
     if (age > 75) { recent[tx] = 1; track(el, tx, hm[1] + ':' + hm[2]); return; }
   }
   track(el, tx, hm ? hm[1] + ':' + hm[2] : null); // kick : l'heure native n'est pas visible, on l'affiche
   recent[tx] = Date.now(); order.push(tx);
   if (order.length > 400) delete recent[order.shift()];
   try { localStorage.setItem('obslink_recent', JSON.stringify(order)); } catch (e) {}
   n++; document.title = 'OBSLINK-MSG-' + n + '|' + tx.slice(0, 100);
 }
 function isMsg(e){ return e.nodeType === 1 && ((e.matches && e.matches(sel)) || (e.querySelector && e.querySelector(sel))); }
 var isKick = /kick\.com/.test(location.host), seen = {}, nseen = 0, q = [], DEBUG = false, quiet = isKick ? 12000 : /twitch\.tv/.test(location.host) ? 15000 : 4000;
 var isTw = /twitch\.tv/.test(location.host), TWC = '.chat-scrollable-area__message-container,[role="log"],.chat-list--default,.chat-list--other';
 if (/youtube\.com/.test(location.host)) sel = 'yt-live-chat-text-message-renderer,yt-live-chat-paid-message-renderer,yt-live-chat-membership-item-renderer'; // une seule detection par message
 if (isKick) sel ='div[data-index][class*="inset-x-0"]'; // kick : uniquement les lignes de message de la liste
 function sig(e){
   var a = []; for (var i = 0; i < e.attributes.length && i < 6; i++) a.push(e.attributes[i].name);
   return e.tagName.toLowerCase() + (e.id ? '#' + e.id.slice(0, 20) : '') + '.' + String(e.className && e.className.baseVal === undefined ? e.className : '').slice(0, 60).replace(/\s+/g, '.') + '[' + a.join(',') + ']';
 }
 // diagnostic kick : signatures des elements ajoutes, relues dans le journal d'OBS
 // 1.03 : heure de chaque nouveau message (YouTube, Twitch ; kick l'affiche deja) et messages supprimes barres au lieu d'etre effaces
 var isYt = /youtube\.com/.test(location.host);
 var stl = document.createElement('style');
 stl.textContent = '.obl-t{opacity:.7;font-size:.85em;margin-right:6px;font-weight:600}.obl-del,.obl-del *{color:#ffd400 !important}.obl-gone,.obl-gone *{color:#ffd400 !important}.obl-gone [id*=menu],.obl-gone [class*=menu],.obl-gone [id*=action],.obl-gone [class*=inline-action],.obl-gone tp-yt-paper-listbox,.obl-gone tp-yt-iron-dropdown,.obl-gone yt-icon-button{display:none !important}.obl-orig{display:block;font-style:italic;word-break:break-word}';
 document.documentElement.appendChild(stl);
 function two(v){ return (v < 10 ? '0' : '') + v; }
 function track(el, tx, lab){
   el.__obsnap = tx; if (!el.__obst) el.__obst = Date.now();
   // texte du message seul (sans pseudo ni menu de moderation) : c'est lui qu'on re-affiche s'il est supprime
   var mb = isYt ? el.querySelector('#message') : isTw ? el.querySelector('[data-a-target=chat-line-message-body]') : null;
   el.__obsmsg = ((mb && mb.textContent) || tx).replace(/\s+/g, ' ').trim();
   if (el.__obstamp) return; el.__obstamp = 1;
   var d = new Date(), sp = document.createElement('span');
   sp.className = 'obl-t'; sp.textContent = lab || (two(d.getHours()) + ':' + two(d.getMinutes()));
   var tg = (isYt && el.querySelector('#content')) || (isKick && el.firstElementChild) || el;
   tg.insertBefore(sp, tg.firstChild);
 }
 function lineOf(nd){
   if (nd && nd.nodeType === 3) nd = nd.parentElement;
   if (!nd || !nd.closest) return null;
   var ln = null;
   if (isYt) ln = nd.closest('yt-live-chat-text-message-renderer');
   else if (isTw) {
     var ct = nd.closest(TWC);
     if (ct && nd !== ct) { ln = nd; while (ln.parentElement && ln.parentElement !== ct && !ln.parentElement.matches(TWC)) ln = ln.parentElement; }
   }
   return ln && ln.__obsnap ? ln : null;
 }
 var DELRE = /(message (deleted|removed|supprim)|supprim.{0,12}par un mod)/i;
 function markDel(el){
   el.__obdel = 1; el.classList.add('obl-del');
   var s = document.createElement('span'); s.className = 'obl-orig'; s.textContent = el.__obsmsg || el.__obsnap;
   el.appendChild(s);
   document.title = 'OBSLINK-DBG-SUPPRIME ' + el.__obsnap.slice(0, 80);
 }
 var KEEPDEL = false; // conservation des messages supprimes : DESACTIVEE (YouTube/Twitch ne laissent que « message supprime », rien a re-afficher de facon fiable) ; voir LISEZMOI.txt 1.03
 if (!isKick && KEEPDEL) new MutationObserver(function(ms){
   for (var i = 0; i < ms.length; i++) {
     // YouTube retire la ligne d'un message supprime : on la remet a sa place, barree (le menage du haut de liste est ignore : pas de voisin precedent)
     if (isYt && ms[i].removedNodes.length && ms[i].previousSibling && ms[i].target.isConnected) {
       for (var r = 0; r < ms[i].removedNodes.length; r++) {
         var rm = ms[i].removedNodes[r];
         if (rm.nodeType !== 1 || !rm.__obsnap || rm.__obdel) continue;
         rm.__obdel = 1; rm.classList.add('obl-del'); rm.classList.add('obl-gone');
         var nx = ms[i].nextSibling && ms[i].nextSibling.parentNode === ms[i].target ? ms[i].nextSibling : null;
         ms[i].target.insertBefore(rm, nx);
         document.title = 'OBSLINK-DBG-SUPPRIME-YT ' + rm.__obsnap.slice(0, 80);
       }
     }
     var el = lineOf(ms[i].target);
     if (el && !el.__obdel && ((el.hasAttribute && el.hasAttribute('is-deleted')) || DELRE.test(el.textContent))) markDel(el);
   }
 }).observe(document.documentElement, {childList: true, subtree: true, characterData: true, attributes: true, attributeFilter: ['is-deleted', 'class']});
 // 1.05 YouTube : MIROIR du chat. Chaque ligne recue est copiee dans notre propre liste ; YouTube peut effacer/masquer l'original, la copie reste.
 // Un message supprime (is-deleted, texte « message supprime » ou ligne retiree) est repasse en rouge, avec son texte d'origine.
 var DELYT = /^[\[\(]?\s*(message (supprim|retir|deleted|removed)|ce message a ete)/i;
 if (isYt) (function(){
   var st2 = document.createElement('style');
   st2.textContent = '#item-scroller{visibility:hidden !important}#contents #show-more{display:none !important}'
     + '#obl-mir{position:absolute;left:0;right:0;top:0;bottom:0;overflow-y:auto;overflow-x:hidden;z-index:9;background:var(--yt-live-chat-background-color,#0f0f0f)}'
     + '.obl-row{display:flex;align-items:flex-start;padding:4px 12px;font-size:13px;line-height:16px;color:var(--yt-live-chat-primary-text-color,#fff);overflow-wrap:break-word;word-break:break-word}'
     + '.obl-row .obl-t{flex:none;opacity:.7;font-size:.85em;margin-right:6px;font-weight:600}.obl-c{flex:1;min-width:0;display:flex;align-items:flex-start}'
     + '.obl-av{flex:none;width:24px;height:24px;border-radius:50%;margin-right:8px}.obl-b{flex:1;min-width:0}'
     + '.obl-n{font-weight:500;margin-right:8px;color:var(--yt-live-chat-secondary-text-color,#aaa)}.obl-m img{height:20px;width:20px;vertical-align:middle;margin:0 1px}'
     + '.obl-row[data-at=owner] .obl-n{background:#ffd600;color:#000;padding:0 4px;border-radius:2px}'
     + '.obl-row[data-at=moderator] .obl-n{color:#5e84f1}.obl-row[data-at=member] .obl-n{color:#2ba640}'
     + '.obl-x{display:block;font-style:italic;opacity:.9}.obl-row[data-k=auto-mod-message]{border-left:3px solid #ff9800}'
     + '.obl-red .obl-m,.obl-red .obl-m *,.obl-red .obl-x{color:#ff3b30 !important}';
   document.documentElement.appendChild(st2);
   var itemsEl = null, mir = null, inn = null, pin = true, ids = {}, MAXR = 1500, RICH = /text-message/, SKIP = /engagement|product-picker|placeholder|view-model|ticker/;
   function mTxt(el){ var m = el.querySelector('#message'); return m ? (m.textContent || '').replace(/\s+/g, ' ').trim() : ''; }
   function isDel(el){ if (el.hasAttribute('is-deleted')) return true; var m = mTxt(el); return !!m && DELYT.test(m); }
   function red(row){ if (row.__has) row.classList.add('obl-red'); }
   function stick(){ if (modeBackTo1()) pin = true; if (slowFollow(mir)) return; if (pin && mir) mir.scrollTop = mir.scrollHeight; }
   function fill(el, row, tries){
     if (isDel(el)) { red(row); return; }
     var tx = (el.textContent || '').replace(/\s+/g, ' ').trim();
     if (!tx) { if (tries < 10) setTimeout(function(){ fill(el, row, tries + 1); }, 150); else if (!row.__has && row.parentNode) row.parentNode.removeChild(row); return; }
     var c = row.__c, tg = el.tagName.toLowerCase();
     c.textContent = '';
     var mm = RICH.test(tg) ? el.querySelector('#message') : null;
     if (mm) {
       var im = el.querySelector('#author-photo img'), an = el.querySelector('#author-name');
       if (im && im.src) { var av = document.createElement('img'); av.className = 'obl-av'; av.src = im.src; c.appendChild(av); }
       var b = document.createElement('div'), n = document.createElement('span'), ms = document.createElement('span');
       b.className = 'obl-b'; n.className = 'obl-n'; ms.className = 'obl-m';
       n.textContent = an ? (an.textContent || '').replace(/[\u200b\s]+/g, ' ').trim() : '';
       for (var q = 0; q < mm.childNodes.length; q++) {
         var nd = mm.childNodes[q];
         if (nd.nodeType === 1 && nd.tagName === 'IMG') ms.appendChild(nd.cloneNode(false)); else ms.appendChild(document.createTextNode(nd.textContent || ''));
       }
       b.appendChild(n); b.appendChild(ms); c.appendChild(b);
     } else { var s = document.createElement('span'); s.className = 'obl-x'; s.textContent = tx; c.appendChild(s); }
     row.__has = 1; stick();
   }
   function add(el, hist){
     if (!mir || el.nodeType !== 1 || SKIP.test(el.tagName.toLowerCase())) return;
     if (el.id) { if (ids[el.id]) return; ids[el.id] = 1; }
     var row = document.createElement('div'); row.className = 'obl-row';
     row.setAttribute('data-k', el.tagName.toLowerCase().replace(/^yt-live-chat-|-renderer$/g, ''));
     var at = el.getAttribute('author-type'); if (at) row.setAttribute('data-at', at);
     if (!hist) { var d = new Date(), sp = document.createElement('span'); sp.className = 'obl-t'; sp.textContent = two(d.getHours()) + ':' + two(d.getMinutes()); row.appendChild(sp); }
     var c = document.createElement('div'); c.className = 'obl-c'; row.appendChild(c); row.__c = c;
     inn.appendChild(row); el.__oblrow = row;
     while (inn.childElementCount > MAXR) inn.removeChild(inn.firstChild);
     fill(el, row, 0);
     setTimeout(function(){ if (!row.classList.contains('obl-red')) fill(el, row, 99); }, 1500);
   }
   function topOf(nd){ while (nd && nd.parentNode !== itemsEl) nd = nd.parentNode; return nd; }
   var obs = new MutationObserver(function(ms){
     for (var i = 0; i < ms.length; i++) {
       var m = ms[i];
       if (m.target === itemsEl) {
         for (var a = 0; a < m.addedNodes.length; a++) add(m.addedNodes[a], false);
         for (var r = 0; r < m.removedNodes.length; r++) { var rm = m.removedNodes[r]; if (m.previousSibling && rm.__oblrow) red(rm.__oblrow); }
         continue;
       }
       var it = topOf(m.target);
       if (it && it.__oblrow && !it.__oblrow.classList.contains('obl-red') && isDel(it)) red(it.__oblrow);
     }
   });
   setInterval(function(){
     stick();
     var cur = document.querySelector('#item-scroller #items');
     if (!cur || cur === itemsEl) return;
     obs.disconnect(); itemsEl = cur;
     var host = cur.closest('#contents') || cur.parentNode;
     if (mir && mir.parentNode) mir.parentNode.removeChild(mir);
     mir = document.createElement('div'); mir.id = 'obl-mir'; inn = document.createElement('div'); mir.appendChild(inn); host.appendChild(mir);
     pin = true; ids = {};
     mir.addEventListener('scroll', function(){ pin = mir.scrollHeight - mir.scrollTop - mir.clientHeight < 40; });
     if (window.ResizeObserver) { var ro = new ResizeObserver(function(){ stick(); }); ro.observe(mir); ro.observe(inn); }
     for (var k = 0; k < cur.children.length; k++) add(cur.children[k], true);
     obs.observe(cur, {childList: true, subtree: true, characterData: true, attributes: true, attributeFilter: ['is-deleted']});
     stick();
   }, 700);
 })();
 // 1.05 Twitch : l'heure ajoutee au-dessus des messages agrandit la liste apres le defilement de Twitch -> le bas etait coupe ; on recolle en bas a chaque changement de hauteur (sauf si l'utilisateur est remonte lire)
 if (isTw) (function(){
   // 1.08 : l'ascenseur reste en bas (controle toutes les 250 ms + a chaque changement) tant que l'utilisateur n'a pas remonte lui-meme
   var sc = null, pin = true, usr = 0;
   function down(){ if (modeBackTo1()) pin = true; if (slowFollow(sc)) return; if (pin && sc && sc.scrollHeight - sc.scrollTop - sc.clientHeight > 1) sc.scrollTop = sc.scrollHeight; }
   function mark(){ usr = Date.now(); }
   setInterval(function(){
     var c = document.querySelector('.chat-scrollable-area__message-container');
     if (!c) return;
     var e = c.parentElement, f = null;
     while (e && e !== document.body) {
       var oy = getComputedStyle(e).overflowY;
       if (oy !== 'visible' && oy !== 'clip' && e.scrollHeight > e.clientHeight + 1) { f = e; break; }
       e = e.parentElement;
     }
     if (f && f !== sc) {
       sc = f; pin = true;
       sc.addEventListener('wheel', mark, {passive: true}); sc.addEventListener('mousedown', mark, true); sc.addEventListener('touchstart', mark, {passive: true}); sc.addEventListener('keydown', mark, true);
       sc.addEventListener('scroll', function(){ if (Date.now() - usr < 1500) pin = sc.scrollHeight - sc.scrollTop - sc.clientHeight < 60; }, {passive: true});
       if (window.ResizeObserver) { var ro = new ResizeObserver(down); ro.observe(c); ro.observe(sc); }
       new MutationObserver(function(){ down(); setTimeout(down, 100); setTimeout(down, 400); }).observe(c, {childList: true, subtree: true});
     }
     down();
   }, 250);
 })();
)JS" R"JS(
 // 1.11 ralentissement du chat : window.__oblSlow = 1 (normal), 2..6 (le chat avance N fois moins vite), 0 (arret : l'ascenseur ne bouge plus, l'utilisateur le fait avancer)
 var prevN = 1;
 function slowMode(){ var v = window.__oblSlow; return (typeof v === 'number') ? v : 1; }
 function modeBackTo1(){ var n = slowMode(), r = prevN !== 1 && n === 1; prevN = n; return r; }
 function userBusy(sc){ return sc.__obldown || Date.now() - (sc.__oblusr || 0) < 4000; }
 function watchUser(sc){
   if (sc.__oblw) return; sc.__oblw = 1;
   var mark = function(){ sc.__oblusr = Date.now(); };
   ['wheel', 'touchstart', 'keydown'].forEach(function(t){ sc.addEventListener(t, mark, {passive: true, capture: true}); });
   sc.addEventListener('mousedown', function(){ sc.__obldown = 1; mark(); }, true);
   window.addEventListener('mouseup', function(){ sc.__obldown = 0; mark(); }, true);
   // la page (Twitch, kick) remet l'ascenseur en bas toute seule : on le ramene a la position voulue avant l'affichage
   sc.addEventListener('scroll', function(){
     if (slowMode() === 1 || userBusy(sc) || sc.__oblpos === undefined) return;
     if (Math.abs(sc.scrollTop - sc.__oblpos) > 1) sc.scrollTop = sc.__oblpos;
   }, {passive: true});
 }
 // vrai si le mode ralenti/arret gere le defilement (le code qui colle en bas ne doit alors rien faire)
 function slowFollow(sc){
   var n = slowMode();
   if (n === 1) { if (sc) sc.__oblpos = undefined; return false; }
   if (!sc) return true;
   watchUser(sc);
   var mx = sc.scrollHeight - sc.clientHeight;
   sc.__oblN = n;
   if (sc.__oblpos === undefined || userBusy(sc)) { sc.__oblpos = sc.scrollTop; sc.__oblmx = mx; return true; }
   var d = mx - sc.__oblmx; sc.__oblmx = mx;
   if (d !== 0) sc.__oblpos = Math.max(0, Math.min(mx, sc.__oblpos + (d < 0 ? d : (n > 0 ? d / n : 0))));
   if (Math.abs(sc.scrollTop - sc.__oblpos) > 1) sc.scrollTop = sc.__oblpos;
   return true;
 }
 // 1.07 kick : meme probleme (l'heure ajoutee agrandit la ligne apres le defilement) ; liste virtuelle : on suit la hauteur du conteneur des lignes
 // 1.11 survol de 3 s sur un pseudo : le plugin ouvre une fenetre avec les seuls messages de cette personne (titre OBSLINK-USR)
 (function(){
   var HOV = 3000, timer = null, cur = null, un = 0;
   var rowSel = isYt ? '.obl-row' : isTw ? '[data-a-target="chat-line-message"]' : 'div[data-index][class*="inset-x-0"]';
   function clean(s){ return (s || '').replace(/[​\s]+/g, ' ').trim(); }
   function info(row){
     var u = '', m = '', t = '', te = row.querySelector('.obl-t');
     if (te) t = clean(te.textContent);
     if (isYt) { var n = row.querySelector('.obl-n'), b = row.querySelector('.obl-m'); if (!n || !b) return null; u = clean(n.textContent); m = clean(b.textContent); }
     else if (isTw) { var n2 = row.querySelector('.chat-author__display-name,[data-a-target="chat-message-username"]'), b2 = row.querySelector('[data-a-target="chat-line-message-body"]'); if (!n2 || !b2) return null; u = clean(n2.textContent); m = clean(b2.textContent); }
     else {
       var all = clean(row.textContent), tx = all.replace(/^(\d{2}:\d{2}\s*)+/, ''), k = tx.indexOf(':');
       if (k < 1) return null;
       u = tx.slice(0, k).trim(); m = tx.slice(k + 1).trim();
       if (!t) { var hm = all.match(/^\d{2}:\d{2}/); t = hm ? hm[0] : ''; }
     }
     return u ? {u: u, m: m, t: t} : null;
   }
   function nameEl(t){
     if (!t || !t.closest) return null;
     if (isYt) return t.closest('.obl-n');
     if (isTw) return t.closest('.chat-author__display-name,[data-a-target="chat-message-username"]');
     var row = t.closest(rowSel), inf = row && info(row);
     if (!inf) return null;
     var e = t;
     while (e && e !== row) { var tx = clean(e.textContent).replace(/:$/, '').trim(); if (tx === inf.u) return e; if (tx.length > inf.u.length + 2) break; e = e.parentElement; }
     return null;
   }
   function fire(el){
     var row = el.closest(rowSel), inf = row && info(row);
     if (!inf) return;
     var list = [], all = document.querySelectorAll(rowSel);
     for (var i = 0; i < all.length; i++) { var x = info(all[i]); if (x && x.u.toLowerCase() === inf.u.toLowerCase()) list.push([x.t, x.m.slice(0, 300)]); }
     document.title = 'OBSLINK-USR-' + (++un) + '|' + JSON.stringify({u: inf.u, m: list.slice(-50)});
   }
   document.addEventListener('mouseover', function(ev){
     var el = nameEl(ev.target);
     if (el === cur) return;
     cur = el; clearTimeout(timer);
     if (el) timer = setTimeout(function(){ if (cur === el) fire(el); }, HOV);
   }, true);
   document.addEventListener('mouseleave', function(){ cur = null; clearTimeout(timer); }, true);
   document.addEventListener('mousedown', function(){ cur = null; clearTimeout(timer); }, true);
 })();
 if (isKick) (function(){
   var sc = null, box = null, pin = true;
   function down(){ if (modeBackTo1()) pin = true; if (slowFollow(sc)) return; if (pin && sc) sc.scrollTop = sc.scrollHeight; }
   setInterval(function(){
     var r = document.querySelector('div[data-index][class*="inset-x-0"]');
     if (!r || !r.parentElement || r.parentElement === box) return;
     var c = r.parentElement, e = c;
     while (e && e !== document.body) { var oy = getComputedStyle(e).overflowY; if (oy === 'auto' || oy === 'scroll') break; e = e.parentElement; }
     if (!e || e === document.body) return;
     box = c; sc = e; pin = true;
     sc.addEventListener('scroll', function(){ pin = sc.scrollHeight - sc.scrollTop - sc.clientHeight < 60; }, {passive: true});
     if (window.ResizeObserver) { var ro = new ResizeObserver(down); ro.observe(c); ro.observe(sc); }
     new MutationObserver(function(){ down(); setTimeout(down, 120); setTimeout(down, 400); }).observe(c, {childList: true, subtree: true});
   }, 1000);
 })();
 if (DEBUG) setInterval(function(){ if (q.length) document.title = 'OBSLINK-DBG-' + q.shift(); }, 400);
 new MutationObserver(function(ms){
   if (Date.now() - t0 < quiet) return;
   if (DEBUG) for (var i = 0; i < ms.length; i++) for (var k = 0; k < ms[i].addedNodes.length; k++) {
     var e = ms[i].addedNodes[k];
     if (e.nodeType === 1 && nseen < 60) { var s = sig(e); if (!seen[s]) { seen[s] = 1; nseen++; q.push(s); } }
   }
   for (var i = 0; i < ms.length; i++) {
     var a = ms[i].addedNodes;
     for (var k = 0; k < a.length; k++) {
       var nd = a[k];
       if (nd.nodeType !== 1) continue;
       var el = isTw ? null : ((nd.matches && nd.matches(sel)) ? nd : (nd.querySelector ? nd.querySelector(sel) : null));
       // Twitch : tout element ajoute dans la liste des messages (conteneur) est une ligne de chat
       if (!el && isTw && nd.closest) {
         var ct = nd.closest(TWC);
         if (ct) { var ln = nd; while (ln.parentElement && ln.parentElement !== ct && !ln.parentElement.matches(TWC)) ln = ln.parentElement; el = ln; }
       }
       if (el) (function(el){ setTimeout(function(){ check(el); }, 250); })(el);
     }
   }
 }).observe(document.documentElement, {childList: true, subtree: true});
})();
)JS";

// Page /live d'une chaine (@nom) : on repere le direct en cours (lien canonique) puis on ouvre son chat.
static const char* kYtLiveScript = R"JS(
(function(){
 if (!/youtube\.com\/(@|channel\/|c\/)[^\/]+\/live/.test(location.href)) return;
 var tries = 0;
 var t = setInterval(function(){
   var c = document.querySelector('link[rel=canonical]');
   var m = c && c.href.match(/[?&]v=([\w-]{11})/);
   if (m) { clearInterval(t); location.href = 'https://www.youtube.com/live_chat?is_popout=1@DARK@&v=' + m[1]; return; }
   // pas (encore) de direct : on recharge la page toutes les 30 s pour detecter son debut
   if (++tries % 60 === 0) location.reload();
 }, 500);
})();
)JS";

static void ApplyReferenceSize();
static int g_aliasCounter = 0;

class ChatDock : public QWidget
{
    Q_OBJECT
public slots:
    void OnUrl(const QString& u) { blog(LOG_INFO, TAG "chat %s : page %s", Key(), tostdu8(u.left(160)).c_str()); }
    void OnTitle(const QString& t)
    {
        if (t.startsWith("OBSLINK-DBG-")) {
            blog(LOG_INFO, TAG "chat %s : element ajoute %s", Key(), tostdu8(t.mid(12).left(200)).c_str());
            return;
        }
        if (t.startsWith("OBSLINK-USR-")) {
            if (t == lastUsr_) return;
            lastUsr_ = t;
            ShowUserPopup(t.mid(t.indexOf('|') + 1));
            return;
        }
        if (!t.startsWith("OBSLINK-MSG-")) return;
        // le navigateur renotifie parfois un titre inchange (toutes les 60 s sur kick) : ce n'est pas un nouveau message
        if (t == lastTitle_) return;
        lastTitle_ = t;
        blog(LOG_INFO, TAG "chat %s : nouveau message detecte (%s, son %s)", Key(), tostdu8(t).c_str(), cfg_.enabled ? "actif" : "coupe");
        OnNewMessage();
    }
public:
    enum Kind { Kick, YouTube, Twitch };

    ChatDock(Kind kind) : kind_(kind)
    {
        auto lay = new QVBoxLayout(this);
        lay->setContentsMargins(4, 4, 4, 4);
        auto row = new QHBoxLayout();
        edit_ = new QLineEdit();
        const char* ph = kind == Kick ? "Chat.Kick.Placeholder" : kind == YouTube ? "Chat.YouTube.Placeholder" : "Chat.Twitch.Placeholder";
        edit_->setPlaceholderText(QString::fromUtf8(obs_module_text(ph)));
        go_ = new QPushButton(QString::fromUtf8(obs_module_text("Chat.Show")));
        sound_ = new QPushButton(); // roue dentee (reglages du chat)
        sound_->setIcon(GearIcon(palette().buttonText().color()));
        sound_->setIconSize(QSize(20, 20));
        sound_->setToolTip(QString::fromUtf8(obs_module_text("Chat.SoundTip")));
        sound_->setFixedWidth(32);
        row->addWidget(edit_, 1);
        row->addWidget(go_);
        row->addWidget(sound_);
        lay->addLayout(row);
        info_ = new QLabel(QString::fromUtf8(obs_module_text("Chat.Hint")));
        info_->setWordWrap(true);
        lay->addWidget(info_);
        lay_ = lay;
        alias_ = "obslinkchat" + std::to_string(++g_aliasCounter);
        connect(go_, &QPushButton::clicked, this, [this]() { Apply(true); });
        connect(edit_, &QLineEdit::returnPressed, this, [this]() { Apply(true); });
        connect(sound_, &QPushButton::clicked, this, [this]() { ShowMenu(QCursor::pos()); });
        setContextMenuPolicy(Qt::CustomContextMenu);
        connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& p) { ShowMenu(mapToGlobal(p)); });
        timer_.start();
        setMinimumSize(260, 240);
        resize(404, 952);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    ~ChatDock() { StopSound(); }

    QSize sizeHint() const override { return pref_.isValid() ? pref_ : QSize(404, 952); }

    // Taille preferee : la sienne si memorisee, sinon celle du dock Twitch (reference).
    void SetPreferredSize(const QSize& s) { if (s.isValid()) { pref_ = s; resize(s); } }
    void SaveSizeNow()
    {
        if (!isVisible() || width() < 200 || height() < 200) return;
        auto j = ReadConfig();
        j[std::string(Key()) + "_size"] = { width(), height() };
        WriteConfig(j);
    }
    bool IsReference() const { return kind_ == Twitch; }
    static QSize LoadSize(const char* key)
    {
        auto j = ReadConfig();
        std::string k = std::string(key) + "_size";
        if (j.contains(k) && j[k].is_array() && j[k].size() == 2)
            return QSize(j[k][0].get<int>(), j[k][1].get<int>());
        return QSize();
    }

protected:
    void resizeEvent(QResizeEvent* e) override
    {
        QWidget::resizeEvent(e);
        if (!isVisible() || width() < 200 || height() < 200) return;
        pref_ = size();
        if (!saveTimer_) {
            saveTimer_ = new QTimer(this);
            saveTimer_->setSingleShot(true);
            connect(saveTimer_, &QTimer::timeout, this, [this]() {
                auto j = ReadConfig();
                j[std::string(Key()) + "_size"] = { pref_.width(), pref_.height() };
                WriteConfig(j);
            });
        }
        saveTimer_->start(1500);
    }

public:
    QSize minimumSizeHint() const override { return QSize(260, 240); }

    const char* Key() const { return kind_ == Kick ? "kick" : kind_ == YouTube ? "youtube" : "twitch"; }

    void LoadSaved()
    {
        auto j = ReadConfig();
        if (j.contains(Key()) && j[Key()].is_string())
            edit_->setText(QString::fromUtf8(j[Key()].get<std::string>().c_str()));
        {
            QSize s = LoadSize(Key());
            if (!s.isValid()) s = LoadSize("twitch"); // les autres docks prennent la taille du dock Twitch
            SetPreferredSize(s);
        }
        std::string sk = std::string(Key()) + "_sound";
        if (j.contains(sk) && j[sk].is_object()) {
            auto& s = j[sk];
            cfg_.enabled = s.value("enabled", false);
            cfg_.file = s.value("file", cfg_.file);
            cfg_.volume = std::max(0, std::min(100, s.value("volume", 60)));
            cfg_.dark = s.value("dark", true);
            cfg_.slow = std::max(0, std::min(6, s.value("slow", 1)));
        }
        if (edit_->text().trimmed().isEmpty()) {
            // rien de saisi : nom de compte memorise par OBS dans le profil (aucun jeton n'est lu)
            config_t* pc = obs_frontend_get_profile_config();
            const char* v = nullptr;
            if (pc && kind_ == Twitch) v = config_get_string(pc, "Twitch", "Name");
            if (pc && kind_ == YouTube) v = config_get_string(pc, "YouTube", "ChannelName");
            // kick : OBS ne garde pas le nom de la chaine ; on essaie le meme pseudo que Twitch (modifiable ensuite)
            if (pc && kind_ == Kick) { v = config_get_string(pc, "Twitch", "Name"); if (!v || !*v) v = config_get_string(pc, "YouTube", "ChannelName"); }
            if (v && *v) edit_->setText((kind_ == YouTube ? QString("@") : QString()) + QString::fromUtf8(v));
        }
        if (!edit_->text().trimmed().isEmpty())
            Apply(false);
    }

private:
    QString BuildUrl(const QString& in) const
    {
        QString s = in.trimmed();
        if (s.isEmpty()) return QString();
        if (kind_ == Kick) {
            auto m = QRegularExpression(R"(kick\.com/(?:popout/)?([A-Za-z0-9_\-]+))").match(s);
            QString name = m.hasMatch() ? m.captured(1) : s;
            if (!QRegularExpression(R"(^[A-Za-z0-9_\-]+$)").match(name).hasMatch()) return QString();
            name = name.toLower().replace('_', '-');
            return "https://kick.com/popout/" + name + "/chat";
        }
        if (kind_ == Twitch) {
            auto m = QRegularExpression(R"(twitch\.tv/(?:popout/)?([A-Za-z0-9_]+))").match(s);
            QString name = m.hasMatch() ? m.captured(1) : s;
            if (!QRegularExpression(R"(^[A-Za-z0-9_]+$)").match(name).hasMatch()) return QString();
            return "https://www.twitch.tv/popout/" + name.toLower() + (cfg_.dark ? "/chat?popout=&darkpopout" : "/chat?popout=");
        }
        if (QRegularExpression(R"(^@[A-Za-z0-9_.\-]+$)").match(s).hasMatch())
            return "https://www.youtube.com/" + s + "/live";
        auto m = QRegularExpression(R"((?:[?&]v=|youtu\.be/|/live/|/embed/)([A-Za-z0-9_\-]{11}))").match(s);
        QString id = m.hasMatch() ? m.captured(1) : s;
        if (!QRegularExpression(R"(^[A-Za-z0-9_\-]{11}$)").match(id).hasMatch()) return QString();
        return QString("https://www.youtube.com/live_chat?is_popout=1") + (cfg_.dark ? "&dark_theme=1" : "") + "&v=" + id;
    }

    void Apply(bool save)
    {
        QString url = BuildUrl(edit_->text());
        if (url.isEmpty()) {
            info_->setText(QString::fromUtf8(obs_module_text("Chat.BadInput")));
            info_->show();
            return;
        }
        if (!g_cef) {
            info_->setText(QString::fromUtf8(obs_module_text("Chat.NoBrowser")));
            info_->show();
            return;
        }
        if (save) {
            auto j = ReadConfig();
            j[Key()] = tostdu8(edit_->text().trimmed());
            WriteConfig(j);
        }
        info_->hide();
        if (web_) {
            web_->setURL(url.toStdString());
        } else {
            g_cef->wait_for_browser_init();
            web_ = g_cef->create_widget(this, url.toStdString(), nullptr);
            if (web_) {
                web_->setStartupScript(BuildStartupScript());
                QObject::connect(web_, SIGNAL(titleChanged(QString)), this, SLOT(OnTitle(QString)));
                QObject::connect(web_, SIGNAL(urlChanged(QString)), this, SLOT(OnUrl(QString)));
                lay_->addWidget(web_, 1);
            }
        }
    }

    std::string BuildStartupScript() const
    {
        std::string ytScript = kYtLiveScript;
        ytScript.replace(ytScript.find("@DARK@"), 6, cfg_.dark ? "&dark_theme=1" : "");
        return "window.__oblSlow=" + std::to_string(cfg_.slow) + ";" + kWatchScript + ytScript;
    }

    // applique tout de suite le defilement choisi a la page ouverte (et le garde pour les rechargements)
    void ApplySlow()
    {
        if (!web_) return;
        web_->setStartupScript(BuildStartupScript());
        web_->executeJavaScript("window.__oblSlow=" + std::to_string(cfg_.slow) + ";");
    }

    // fenetre des messages d'un seul pseudo : molette pour parcourir, se ferme des que la souris en sort
    void ShowUserPopup(const QString& json)
    {
        auto doc = QJsonDocument::fromJson(json.toUtf8());
        if (!doc.isObject()) return;
        QString user = doc.object().value("u").toString();
        QJsonArray arr = doc.object().value("m").toArray();
        if (user.isEmpty()) return;
        if (popup_) popup_->close();
        const QString bg = cfg_.dark ? "#18181b" : "#ffffff", fg = cfg_.dark ? "#efeff1" : "#18181b", dim = cfg_.dark ? "#adadb8" : "#6b6b76";
        auto dlg = new QDialog(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setAttribute(Qt::WA_ShowWithoutActivating);
        dlg->setStyleSheet(QString("QDialog{background:%1;border:1px solid %2;} QTextBrowser{background:%1;color:%3;border:none;}").arg(bg, dim, fg));
        auto lay = new QVBoxLayout(dlg);
        lay->setContentsMargins(2, 2, 2, 2);
        auto tb = new QTextBrowser(dlg);
        tb->setOpenLinks(false);
        QString html = QString("<div style='font-size:13px'><b>%1</b> <span style='color:%2'>(%3)</span></div><hr>").arg(user.toHtmlEscaped(), dim).arg(arr.size());
        for (const auto& v : arr) {
            QJsonArray r = v.toArray();
            QString t = r.size() > 0 ? r[0].toString() : QString(), m = r.size() > 1 ? r[1].toString() : QString();
            html += QString("<div style='margin-bottom:5px'><span style='color:%1'>%2</span> %3</div>").arg(dim, t.toHtmlEscaped(), m.toHtmlEscaped());
        }
        tb->setHtml(html);
        lay->addWidget(tb);
        const int W = 380;
        tb->document()->setTextWidth(W - 24);
        const int H = std::max(70, std::min(420, (int)tb->document()->size().height() + 16));
        dlg->resize(W, H);
        QPoint c = QCursor::pos();
        QScreen* sc = QGuiApplication::screenAt(c);
        QRect ar = sc ? sc->availableGeometry() : QRect(0, 0, 1920, 1080);
        int x = std::max(ar.left(), std::min(c.x() - W / 2, ar.right() - W + 1));
        int y = std::max(ar.top(), std::min(c.y() - 20, ar.bottom() - H + 1));
        dlg->move(x, y);
        auto poll = new QTimer(dlg);
        connect(poll, &QTimer::timeout, dlg, [dlg]() { if (!dlg->frameGeometry().contains(QCursor::pos())) dlg->close(); });
        poll->start(100);
        popup_ = dlg;
        dlg->show();
        dlg->raise();
        tb->verticalScrollBar()->setValue(tb->verticalScrollBar()->maximum());
    }

    void OnNewMessage()
    {
        if (!cfg_.enabled) return;
        if (timer_.elapsed() < 800) return; // anti-rafale
        timer_.restart();
        PlaySoundNow();
    }

    void LogMci(MCIERROR err, const char* what)
    {
        wchar_t buf[256] = {0};
        mciGetErrorStringW(err, buf, 255);
        blog(LOG_WARNING, TAG "chat %s : son (%s) : %s", Key(), what, tostdu8(QString::fromWCharArray(buf)).c_str());
    }

    void StopSound()
    {
        std::wstring a(alias_.begin(), alias_.end());
        std::wstring cmd = L"close " + a;
        mciSendStringW(cmd.c_str(), nullptr, 0, nullptr);
    }

    void PlaySoundNow()
    {
        StopSound();
        std::wstring a(alias_.begin(), alias_.end());
        std::wstring f = QDir::toNativeSeparators(QString::fromUtf8(cfg_.file.c_str())).toStdWString();
        // pilote "mpegvideo" : lit aussi les .wav et accepte le reglage de volume (pas le pilote waveaudio)
        std::wstring cmd = L"open \"" + f + L"\" type mpegvideo alias " + a;
        MCIERROR err = mciSendStringW(cmd.c_str(), nullptr, 0, nullptr);
        if (err != 0) {
            cmd = L"open \"" + f + L"\" alias " + a;
            err = mciSendStringW(cmd.c_str(), nullptr, 0, nullptr);
        }
        if (err != 0) { LogMci(err, "open"); return; }
        cmd = L"setaudio " + a + L" volume to " + std::to_wstring(cfg_.volume * 10);
        err = mciSendStringW(cmd.c_str(), nullptr, 0, nullptr);
        if (err != 0) LogMci(err, "volume");
        cmd = L"play " + a + L" from 0";
        err = mciSendStringW(cmd.c_str(), nullptr, 0, nullptr);
        if (err != 0) LogMci(err, "play");
    }

    void SaveSound()
    {
        auto j = ReadConfig();
        j[std::string(Key()) + "_sound"] = { {"enabled", cfg_.enabled}, {"file", cfg_.file}, {"volume", cfg_.volume}, {"dark", cfg_.dark}, {"slow", cfg_.slow} };
        WriteConfig(j);
    }

    void ShowMenu(const QPoint& pos)
    {
        QMenu menu(this);
        auto actOn = menu.addAction(QString::fromUtf8(obs_module_text("Chat.SoundOn")));
        actOn->setCheckable(true);
        actOn->setChecked(cfg_.enabled);
        auto actDark = menu.addAction(QString::fromUtf8(obs_module_text("Chat.Dark")));
        actDark->setCheckable(true);
        actDark->setChecked(cfg_.dark);
        auto slowMenu = menu.addMenu(QString::fromUtf8(obs_module_text("Chat.Slow")));
        QAction* slowActs[7];
        {
            auto grp = new QActionGroup(&menu);
            const int order[7] = {1, 2, 3, 4, 5, 6, 0};
            for (int k = 0; k < 7; k++) {
                slowActs[k] = slowMenu->addAction(SlowLabel(order[k]));
                slowActs[k]->setCheckable(true);
                slowActs[k]->setActionGroup(grp);
                slowActs[k]->setChecked(cfg_.slow == order[k]);
            }
        }
        auto actSize = menu.addAction(QString::fromUtf8(obs_module_text("Chat.SameSize")));
        auto actSet = menu.addAction(QString::fromUtf8(obs_module_text("Chat.SoundSettings")));
        auto actReload = menu.addAction(QString::fromUtf8(obs_module_text("Chat.Reload")));
        auto actReset = menu.addAction(QString::fromUtf8(obs_module_text("Chat.Reset")));
        auto chosen = menu.exec(pos);
        if (chosen == actOn) {
            cfg_.enabled = actOn->isChecked();
            SaveSound();
        } else if (chosen && std::find(slowActs, slowActs + 7, chosen) != slowActs + 7) {
            const int order[7] = {1, 2, 3, 4, 5, 6, 0};
            cfg_.slow = order[std::find(slowActs, slowActs + 7, chosen) - slowActs];
            SaveSound();
            ApplySlow();
        } else if (chosen == actDark) {
            cfg_.dark = actDark->isChecked();
            SaveSound();
            Apply(false); // recharge la page avec le nouveau theme
        } else if (chosen == actSize) {
            ApplyReferenceSize();
        } else if (chosen == actSet) {
            SoundDialog();
        } else if (chosen == actReload) {
            if (web_) web_->reloadPage();
        } else if (chosen == actReset) {
            // detruit le navigateur du dock et le recree depuis l adresse de depart (ex. YouTube bloque sur une mauvaise page)
            if (web_) { lay_->removeWidget(web_); web_->hide(); web_->deleteLater(); web_ = nullptr; }
            Apply(false);
        }
    }

    static QString SlowLabel(int n)
    {
        if (n == 1) return QString::fromUtf8(obs_module_text("Chat.Slow.Normal"));
        if (n == 0) return QString::fromUtf8(obs_module_text("Chat.Slow.Stop"));
        return QString::fromUtf8(obs_module_text("Chat.Slow.Div")).arg(n);
    }

    void SoundDialog()
    {
        QDialog dlg(this);
        dlg.setWindowTitle(QString::fromUtf8(obs_module_text("Chat.SoundSettings")));
        auto form = new QFormLayout(&dlg);
        auto chk = new QCheckBox(QString::fromUtf8(obs_module_text("Chat.SoundOn")));
        chk->setChecked(cfg_.enabled);
        form->addRow(chk);
        auto combo = new QComboBox();
        combo->setEditable(false);
        QDir media("C:/Windows/Media");
        for (const auto& fi : media.entryInfoList({"*.wav"}, QDir::Files, QDir::Name))
            combo->addItem(fi.completeBaseName(), fi.absoluteFilePath());
        QString cur = QString::fromUtf8(cfg_.file.c_str());
        int idx = combo->findData(cur, Qt::UserRole, Qt::MatchFixedString);
        if (idx < 0) {
            combo->addItem(QFileInfo(cur).fileName(), cur);
            idx = combo->count() - 1;
        }
        combo->setCurrentIndex(idx);
        auto browse = new QPushButton(QString::fromUtf8(obs_module_text("Chat.Browse")));
        auto rowSound = new QHBoxLayout();
        rowSound->addWidget(combo, 1);
        rowSound->addWidget(browse);
        form->addRow(QString::fromUtf8(obs_module_text("Chat.Sound")), rowSound);
        auto slider = new QSlider(Qt::Horizontal);
        slider->setRange(0, 100);
        slider->setValue(cfg_.volume);
        auto volLbl = new QLabel(QString::number(cfg_.volume) + " %");
        auto rowVol = new QHBoxLayout();
        rowVol->addWidget(slider, 1);
        rowVol->addWidget(volLbl);
        form->addRow(QString::fromUtf8(obs_module_text("Chat.Volume")), rowVol);
        auto test = new QPushButton(QString::fromUtf8(obs_module_text("Chat.Test")));
        form->addRow(test);
        auto slowBox = new QComboBox();
        const int order[7] = {1, 2, 3, 4, 5, 6, 0};
        for (int k = 0; k < 7; k++) slowBox->addItem(SlowLabel(order[k]), order[k]);
        slowBox->setCurrentIndex(std::max(0, slowBox->findData(cfg_.slow)));
        form->addRow(QString::fromUtf8(obs_module_text("Chat.Slow")), slowBox);
        auto slowHint = new QLabel(QString::fromUtf8(obs_module_text("Chat.Slow.Hint")));
        slowHint->setWordWrap(true);
        form->addRow(slowHint);
        auto bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(bb);
        connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        connect(slider, &QSlider::valueChanged, &dlg, [volLbl](int v) { volLbl->setText(QString::number(v) + " %"); });
        connect(browse, &QPushButton::clicked, &dlg, [&]() {
            QString f = QFileDialog::getOpenFileName(&dlg, QString::fromUtf8(obs_module_text("Chat.Browse")), "C:/Windows/Media",
                                                    "Audio (*.wav *.mp3 *.wma *.m4a)");
            if (f.isEmpty()) return;
            combo->addItem(QFileInfo(f).fileName(), f);
            combo->setCurrentIndex(combo->count() - 1);
        });
        connect(test, &QPushButton::clicked, &dlg, [&]() {
            SoundCfg keep = cfg_;
            cfg_.file = tostdu8(combo->currentData().toString());
            cfg_.volume = slider->value();
            PlaySoundNow();
            cfg_.file = keep.file;
            cfg_.volume = keep.volume;
        });
        if (dlg.exec() == QDialog::Accepted) {
            cfg_.enabled = chk->isChecked();
            cfg_.file = tostdu8(combo->currentData().toString());
            cfg_.volume = slider->value();
            cfg_.slow = slowBox->currentData().toInt();
            SaveSound();
            ApplySlow();
        }
        StopSound();
    }

    Kind kind_;
    QLineEdit* edit_ = nullptr;
    QPushButton* go_ = nullptr;
    QPushButton* sound_ = nullptr;
    QLabel* info_ = nullptr;
    QVBoxLayout* lay_ = nullptr;
    QCefWidget* web_ = nullptr;
    SoundCfg cfg_;
    std::string alias_;
    QElapsedTimer timer_;
    QSize pref_;
    QString lastTitle_;
    QString lastUsr_;
    QPointer<QDialog> popup_;
    QTimer* saveTimer_ = nullptr;
};

static ChatDock* g_docks[3] = {nullptr, nullptr, nullptr};

static void MakeDock(int i, ChatDock::Kind k, const char* id, const char* titleKey)
{
    auto d = new ChatDock(k);
    d->setObjectName(id);
    if (!obs_frontend_add_dock_by_id(id, obs_module_text(titleKey), d)) {
        delete d;
        return;
    }
    g_docks[i] = d;
}

// Les docks kick et YouTube prennent la taille du dock Twitch (reference).
static void ApplyReferenceSize()
{
    ChatDock* ref = g_docks[0];
    if (!ref) return;
    auto rdw = qobject_cast<QDockWidget*>(ref->parentWidget());
    if (!rdw || !rdw->isVisible()) return;
    QSize sz = rdw->size();
    auto mw = static_cast<QMainWindow*>(obs_frontend_get_main_window());
    for (int i = 1; i < 3; i++) {
        if (!g_docks[i]) continue;
        auto dw = qobject_cast<QDockWidget*>(g_docks[i]->parentWidget());
        if (!dw || !dw->isVisible()) continue;
        if (dw->isFloating()) {
            dw->resize(sz);
        } else if (mw) {
            mw->resizeDocks({rdw, dw}, {sz.width(), sz.width()}, Qt::Horizontal);
            mw->resizeDocks({rdw, dw}, {sz.height(), sz.height()}, Qt::Vertical);
        }
    }
}

void CreateChatDocks()
{
    MakeDock(0, ChatDock::Twitch, "obslink-chat-twitch", "Chat.Twitch.Title");
    MakeDock(1, ChatDock::Kick, "obslink-chat-kick", "Chat.Kick.Title");
    MakeDock(2, ChatDock::YouTube, "obslink-chat-youtube", "Chat.YouTube.Title");
}

void OnChatDocksFinishedLoading()
{
    if (g_loaded) return;
    g_loaded = true;
    g_cef = obs_browser_init_panel();
    if (g_cef) g_cef->init_browser();
    else blog(LOG_WARNING, TAG "navigateur integre d'OBS indisponible : docks de chat inactifs");
    for (auto d : g_docks)
        if (d) d->LoadSaved();
    // memorise la taille actuelle des trois docks (disposition restauree par OBS)
    QTimer::singleShot(3000, []() { for (auto d : g_docks) if (d) d->SaveSizeNow(); });
}

void OnChatDocksExit()
{
    for (auto d : g_docks) if (d) d->SaveSizeNow();
}

} // namespace obslink

#include "chat-docks.moc"
