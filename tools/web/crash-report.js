// Placed before the program's own JavaScript in both WebAssembly builds (the page and the Node host), and so in
// every thread of them: an error nobody caught (a trap in the engine: an unreachable, a call through a bad
// pointer, memory out of bounds, a stack overflow) is printed whole, with the stack of functions it happened in,
// in the same frame as the native builds' reports. Without it a browser passes on one line of a worker's error.
;(function () { // (the semicolon: the generated code before this ends a statement without one)
  var scope = typeof self !== 'undefined' ? self : null;
  if (!scope || !scope.addEventListener) {
    return; // Node prints an uncaught error with its stack by itself
  }
  var where = typeof WorkerGlobalScope !== 'undefined' && scope instanceof WorkerGlobalScope ? 'a worker thread' : 'the page thread';
  function report(what, error) {
    if (!error || !error.stack) {
      return; // (a worker's error passed on to the page thread: the worker reported it, with its stack)
    }
    var stack = String(error.stack);
    console.error('=== Crash report ===\n' + what + '\nThread: ' + where + (scope.name ? ' (' + scope.name + ')' : '') +
      '\nStack, innermost first:\n' + stack + '\n=== End of the crash report ===');
  }
  scope.addEventListener('error', function (event) {
    report('Uncaught error: ' + event.message, event.error);
  });
  scope.addEventListener('unhandledrejection', function (event) {
    report('Unhandled rejection: ' + (event.reason && event.reason.message ? event.reason.message : event.reason), event.reason);
  });
})();
