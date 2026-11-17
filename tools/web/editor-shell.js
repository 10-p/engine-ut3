// The editor's page elements (a --pre-js of the web editor's page build, with the toolkit's own wx.js): the
// WebAssembly port of wxWidgets draws the main window on #wx-canvas, which takes every pointer event of the page,
// and each other window (a menu, a dialog, a floating frame) on a canvas of its own inside #wx-window-container,
// which lets the pointer through. They lie over the page, above the engine's canvas (#canvas). Made on the page's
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
    if (document.body) {
      make();
    } else {
      document.addEventListener('DOMContentLoaded', make);
    }
  })();
}
