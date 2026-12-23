// The editor's page elements (a --pre-js of the web editor's page build, with the toolkit's own wx.js): the
// WebAssembly port of wxWidgets draws the main window on #wx-canvas, which takes every pointer event of the page,
// and each other window (a menu, a dialog, a floating frame) on a canvas of its own inside #wx-window-container,
// which lets the pointer through. They lie over the page; the engine's canvas (#canvas) lies over them, clipped to
// the editor's views (below). Made on the page's
// main thread only: the engine's thread is a worker, and the toolkit's calls to the page are run here
// (MAIN_THREAD_EM_ASM). The page loads the script with its launcher: the elements show once the toolkit makes its
// main window (wx.js, as the toolkit script installs it).
if (typeof document !== 'undefined' && typeof importScripts === 'undefined') {
  (function () {
    var make = function () {
      if (document.getElementById('wx-main-window')) {
        return;
      }
      var style = document.createElement('style');
      style.textContent =
        '#wx-main-window { position: fixed; left: 0; top: 0; width: 100vw; height: 100vh; z-index: 900; display: none; }\n' +
        '#wx-canvas { position: absolute; left: 0; top: 0; border: 0; }\n' +
        '#wx-window-container { position: fixed; left: 0; top: 0; width: 0; height: 0; z-index: 910; }\n' +
        '#wx-window-container .window { position: absolute; pointer-events: none; z-index: 10;' +
        ' background-color: black; overflow: hidden; width: 0; height: 0; }\n' +
        '#wx-window-container .window-canvas { position: absolute; top: 0; left: 0; pointer-events: none; }\n';
      document.head.appendChild(style);
      var main = document.createElement('div');
      main.id = 'wx-main-window';
      var canvas = document.createElement('canvas');
      canvas.id = 'wx-canvas';
      canvas.width = window.innerWidth;
      canvas.height = window.innerHeight;
      canvas.style.width = window.innerWidth + 'px';
      canvas.style.height = window.innerHeight + 'px';
      canvas.oncontextmenu = function (event) {
        event.preventDefault();
      };
      main.appendChild(canvas);
      var container = document.createElement('div');
      container.id = 'wx-window-container';
      document.body.appendChild(main);
      document.body.appendChild(container);
    };
    // The engine's canvas lies over the toolkit's windows and the editor's views (their places on the page and the
    // toolkit's page window each lies in, 0 for the main one, are the canvas's data-view-rects, set by the engine:
    // "x,y,width,height,window;..."). Every frame it is clipped to what of the views no toolkit window above them
    // covers: there the canvas shows the views and takes the pointer, everywhere else the toolkit's own elements
    // below it do (#wx-canvas takes all of the toolkit's input; its other windows let the pointer through).
    var isShown = function (element) {
      return element.style.display !== 'none' && element.offsetWidth > 0;
    };
    var zOf = function (element) {
      var z = parseInt(window.getComputedStyle(element).zIndex, 10);
      return isNaN(z) ? 0 : z;
    };
    // (the browser stacks the toolkit's windows by their z-index, then by their order in their container)
    var isAbove = function (a, b, order) {
      var za = zOf(a), zb = zOf(b);
      return za !== zb ? za > zb : order.indexOf(a) > order.indexOf(b);
    };
    var subtract = function (rects, cut) {
      var out = [];
      rects.forEach(function (r) {
        if (cut[0] >= r[2] || cut[2] <= r[0] || cut[1] >= r[3] || cut[3] <= r[1]) {
          out.push(r);
          return;
        }
        var top = Math.max(r[1], cut[1]), bottom = Math.min(r[3], cut[3]);
        if (cut[1] > r[1]) out.push([r[0], r[1], r[2], cut[1]]);
        if (cut[3] < r[3]) out.push([r[0], cut[3], r[2], r[3]]);
        if (cut[0] > r[0]) out.push([r[0], top, cut[0], bottom]);
        if (cut[2] < r[2]) out.push([cut[2], top, r[2], bottom]);
      });
      return out;
    };
    var lastClip = '';
    var clip = function () {
      var canvas = document.getElementById('canvas');
      var container = document.getElementById('wx-window-container');
      if (canvas && container && canvas.dataset.viewRects !== undefined) {
        var order = Array.prototype.slice.call(container.children);
        var windows = order.filter(isShown);
        var box = canvas.getBoundingClientRect();
        var path = '';
        canvas.dataset.viewRects.split(';').forEach(function (place) {
          var p = place.split(',').map(Number);
          if (p.length < 5 || p[2] <= 0 || p[3] <= 0) {
            return;
          }
          var own = p[4] > 0 ? document.getElementById('window-' + p[4]) : null;
          var rects = [[p[0], p[1], p[0] + p[2], p[1] + p[3]]];
          windows.forEach(function (w) {
            if (w !== own && (!own || isAbove(w, own, order))) {
              var r = w.getBoundingClientRect();
              rects = subtract(rects, [r.left, r.top, r.right, r.bottom]);
            }
          });
          rects.forEach(function (r) {
            path += 'M' + (r[0] - box.left) + ' ' + (r[1] - box.top) + 'H' + (r[2] - box.left) + 'V' + (r[3] - box.top) +
              'H' + (r[0] - box.left) + 'Z';
          });
        });
        var value = path ? 'path("' + path + '")' : 'inset(50%)';
        if (value !== lastClip) {
          lastClip = value;
          canvas.style.clipPath = value;
        }
      }
      window.requestAnimationFrame(clip);
    };
    window.requestAnimationFrame(clip);
    // A button pressed on either canvas keeps the pointer there until it is let go: a drag that leaves the view, or
    // one of the toolkit's (a window's edge, a splitter, a scroll bar) that crosses a view.
    document.addEventListener('pointerdown', function (event) {
      var pressed = event.target;
      if (pressed && (pressed.id === 'canvas' || pressed.id === 'wx-canvas') && pressed.setPointerCapture) {
        try {
          pressed.setPointerCapture(event.pointerId);
        } catch (e) {}
      }
    }, true);
    if (document.body) {
      make();
    } else {
      document.addEventListener('DOMContentLoaded', make);
    }
  })();
}
