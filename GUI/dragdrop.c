// Drag-and-drop support: lets .sid files dropped from a file-manager land in
// the playlist. SDL1.2 has no native file-drop event (that's SDL2's
// SDL_DROPFILE), so on X11 we implement the XDND protocol ourselves on top of
// the SysWM (raw X11) events that SDL forwards to the application. On any
// non-X11 build these become harmless no-ops.
//
// This file is #included into GUI.c (single translation unit), so it relies on
// GUI.c's helpers: addDroppedFileToPlaylist(), and the cRSID/SDL globals.

#if defined(SDL_VIDEO_DRIVER_X11)

// GUI.c defines globals named "Screen"/"Font" that collide with Xlib typedefs
// of the same name. We don't use those Xlib types here, so rename them away
// just while Xlib's headers (pulled in by SDL_syswm.h) are parsed.
#define Screen X11Screen
#define Font   X11Font
#include <SDL_syswm.h>
#undef Screen
#undef Font

// XDND atoms (interned once at init), plus the source-window state of an
// in-progress drag. All static: there's only ever one window/drag at a time.
static Display* XdndDisplay = NULL;
static Atom XA_XdndAware, XA_XdndEnter, XA_XdndPosition, XA_XdndStatus,
            XA_XdndDrop, XA_XdndLeave, XA_XdndFinished,
            XA_XdndActionCopy, XA_XdndSelection, XA_XdndTypeList,
            XA_text_uri_list, XA_XdndDataProperty;

static Window XdndSourceWindow = 0; // the dragging client, for replies
static Atom   XdndAcceptedType = None; // text/uri-list if the source offers it
static int    XdndSourceVersion = 0;

#define XDND_VERSION 5


static Window getX11Window (SDL_SysWMinfo* info) {
 // Advertise XdndAware on the WM-managed top-level when available, otherwise on
 // the bare SDL window; the drag source walks down to whichever it finds.
 return info->info.x11.wmwindow ? info->info.x11.wmwindow : info->info.x11.window;
}


// (Re)declare this window as a drop target. Called at startup and again after
// every SDL_SetVideoMode(), because resizing may recreate the X11 window and
// drop the property with it.
static void refreshDragAndDropAware (void) {
 SDL_SysWMinfo info; Window window; Atom version = XDND_VERSION;
 SDL_VERSION(&info.version);
 if ( SDL_GetWMInfo(&info) != 1 || info.subsystem != SDL_SYSWM_X11 ) return;
 XdndDisplay = info.info.x11.display;
 window = getX11Window(&info);
 XChangeProperty( XdndDisplay, window, XA_XdndAware, XA_ATOM, 32,
                  PropModeReplace, (unsigned char*)&version, 1 );
 // also mark the inner SDL window in case the source descends into it
 if ( info.info.x11.window && info.info.x11.window != window )
  XChangeProperty( XdndDisplay, info.info.x11.window, XA_XdndAware, XA_ATOM, 32,
                   PropModeReplace, (unsigned char*)&version, 1 );
}


static void initDragAndDrop (void) {
 SDL_SysWMinfo info;
 SDL_VERSION(&info.version);
 if ( SDL_GetWMInfo(&info) != 1 || info.subsystem != SDL_SYSWM_X11 ) return;
 XdndDisplay = info.info.x11.display;

 XA_XdndAware       = XInternAtom( XdndDisplay, "XdndAware", False );
 XA_XdndEnter       = XInternAtom( XdndDisplay, "XdndEnter", False );
 XA_XdndPosition    = XInternAtom( XdndDisplay, "XdndPosition", False );
 XA_XdndStatus      = XInternAtom( XdndDisplay, "XdndStatus", False );
 XA_XdndDrop        = XInternAtom( XdndDisplay, "XdndDrop", False );
 XA_XdndLeave       = XInternAtom( XdndDisplay, "XdndLeave", False );
 XA_XdndFinished    = XInternAtom( XdndDisplay, "XdndFinished", False );
 XA_XdndActionCopy  = XInternAtom( XdndDisplay, "XdndActionCopy", False );
 XA_XdndSelection   = XInternAtom( XdndDisplay, "XdndSelection", False );
 XA_XdndTypeList    = XInternAtom( XdndDisplay, "XdndTypeList", False );
 XA_text_uri_list   = XInternAtom( XdndDisplay, "text/uri-list", False );
 XA_XdndDataProperty= XInternAtom( XdndDisplay, "CRSID_XDND_DATA", False );

 // SDL forwards otherwise-unhandled X events (ClientMessage, SelectionNotify)
 // to us as SDL_SYSWMEVENTs only once this is enabled.
 SDL_EventState( SDL_SYSWMEVENT, SDL_ENABLE );

 refreshDragAndDropAware();
}


// Does this client offer "text/uri-list"? Checks the (up to 3) types inlined in
// the XdndEnter message, then the source's XdndTypeList property if it set the
// "more than 3 types" flag.
static Atom findUriListType (XClientMessageEvent* e) {
 int i;
 Window source = e->data.l[0];
 if ( !(e->data.l[1] & 1) ) { // 3 types or fewer, all inline
  for (i=2; i<=4; ++i) if ( (Atom)e->data.l[i] == XA_text_uri_list ) return XA_text_uri_list;
  return None;
 }
 { // long type list lives in a property on the source window
  Atom type; int format; unsigned long count, remaining; unsigned char* data = NULL;
  if ( XGetWindowProperty( XdndDisplay, source, XA_XdndTypeList, 0, 1024, False,
                           XA_ATOM, &type, &format, &count, &remaining, &data ) == Success
       && data != NULL ) {
   Atom* atoms = (Atom*)data; Atom found = None;
   for (i=0; i<(int)count; ++i) if ( atoms[i] == XA_text_uri_list ) { found = XA_text_uri_list; break; }
   XFree(data);
   return found;
  }
 }
 return None;
}


static void sendXdndStatus (Window target, Window source, char accept) {
 XClientMessageEvent m;
 memset( &m, 0, sizeof(m) );
 m.type = ClientMessage; m.display = XdndDisplay; m.window = source;
 m.message_type = XA_XdndStatus; m.format = 32;
 m.data.l[0] = target;
 m.data.l[1] = accept ? 1 : 0;     // bit0: will accept a drop here
 m.data.l[2] = 0; m.data.l[3] = 0; // empty rectangle => keep sending positions
 m.data.l[4] = accept ? (long)XA_XdndActionCopy : None;
 XSendEvent( XdndDisplay, source, False, NoEventMask, (XEvent*)&m );
 XFlush( XdndDisplay );
}


static void sendXdndFinished (Window target, Window source, char accepted) {
 XClientMessageEvent m;
 memset( &m, 0, sizeof(m) );
 m.type = ClientMessage; m.display = XdndDisplay; m.window = source;
 m.message_type = XA_XdndFinished; m.format = 32;
 m.data.l[0] = target;
 m.data.l[1] = accepted ? 1 : 0;             // bit0: drop accepted (XDND >= 5)
 m.data.l[2] = accepted ? (long)XA_XdndActionCopy : None;
 XSendEvent( XdndDisplay, source, False, NoEventMask, (XEvent*)&m );
 XFlush( XdndDisplay );
}


static int hexNibble (char c) {
 if ('0'<=c && c<='9') return c-'0';
 if ('a'<=c && c<='f') return c-'a'+10;
 if ('A'<=c && c<='F') return c-'A'+10;
 return -1;
}

// Turn one "file://[host]/path" URI into a local filesystem path, decoding
// %XX escapes. Returns 0 and leaves out[] empty for non-file URIs.
static int uriToPath (const char* uri, char* out, int outsize) {
 const char* p; int o = 0;
 if ( strncmp(uri, "file://", 7) != 0 ) return 0;
 p = strchr( uri+7, '/' ); // skip optional host part, path starts at first '/'
 if ( p == NULL ) return 0;
 for (; *p && o < outsize-1; ++p) {
  if ( p[0]=='%' && hexNibble(p[1])>=0 && hexNibble(p[2])>=0 ) {
   out[o++] = (char)( (hexNibble(p[1])<<4) | hexNibble(p[2]) ); p += 2;
  }
  else out[o++] = *p;
 }
 out[o] = '\0';
 return o > 0;
}


// Parse the received text/uri-list payload and add each playable file.
static void processDroppedUriList (const char* data, unsigned long length) {
 char line[CRSID_PATH_LENGTH_MAX+2], path[CRSID_PATH_LENGTH_MAX+2];
 unsigned long i = 0;
 while ( i < length ) {
  int n = 0;
  while ( i < length && data[i] != '\r' && data[i] != '\n' && n < (int)sizeof(line)-1 )
   line[n++] = data[i++];
  line[n] = '\0';
  while ( i < length && (data[i]=='\r' || data[i]=='\n') ) ++i; // skip line break(s)
  if ( n == 0 || line[0] == '#' ) continue; // blank or comment line
  if ( uriToPath( line, path, sizeof(path) ) ) addDroppedFileToPlaylist( path );
 }
}


// Single entry point, called from mainLoop for every SDL_SYSWMEVENT.
static void handleDropSysWMEvent (SDL_SysWMmsg* msg) {
 XEvent* xe;
 if ( msg == NULL || msg->subsystem != SDL_SYSWM_X11 ) return;
 xe = &msg->event.xevent;

 if ( xe->type == ClientMessage ) {
  XClientMessageEvent* e = &xe->xclient;
  Window target = e->window;

  if ( e->message_type == XA_XdndEnter ) {
   XdndSourceWindow  = e->data.l[0];
   XdndSourceVersion = (e->data.l[1] >> 24) & 0xFF;
   XdndAcceptedType  = findUriListType( e );
  }
  else if ( e->message_type == XA_XdndPosition ) {
   // accept the drop anywhere on the window when the source offers files
   sendXdndStatus( target, (Window)e->data.l[0], XdndAcceptedType != None );
  }
  else if ( e->message_type == XA_XdndLeave ) {
   XdndSourceWindow = 0; XdndAcceptedType = None;
  }
  else if ( e->message_type == XA_XdndDrop ) {
   if ( XdndAcceptedType != None ) { // ask the source to hand over the file list
    Time t = (XdndSourceVersion >= 1 && e->data.l[2]) ? (Time)e->data.l[2] : CurrentTime;
    XConvertSelection( XdndDisplay, XA_XdndSelection, XA_text_uri_list,
                       XA_XdndDataProperty, target, t );
   }
   else sendXdndFinished( target, (Window)e->data.l[0], 0 );
  }
 }
 else if ( xe->type == SelectionNotify ) {
  XSelectionEvent* e = &xe->xselection;
  if ( e->selection != XA_XdndSelection ) return;
  if ( e->property != None ) {
   Atom type; int format; unsigned long count, remaining; unsigned char* data = NULL;
   if ( XGetWindowProperty( XdndDisplay, e->requestor, e->property, 0, 0x100000, False,
                            AnyPropertyType, &type, &format, &count, &remaining, &data ) == Success
        && data != NULL ) {
    processDroppedUriList( (const char*)data, count );
    XFree( data );
   }
   XDeleteProperty( XdndDisplay, e->requestor, e->property );
  }
  if ( XdndSourceWindow ) sendXdndFinished( e->requestor, XdndSourceWindow, e->property != None );
  XdndSourceWindow = 0; XdndAcceptedType = None;
 }
}


#else // ---- non-X11 builds: drag-and-drop unavailable, compile to nothing ----

static void initDragAndDrop (void) {}
static void refreshDragAndDropAware (void) {}
static void handleDropSysWMEvent (SDL_SysWMmsg* msg) { (void)msg; }

#endif
