#!/usr/bin/env python3
"""Save the picture of an X window as PNG, read through Xlib (XGetImage): for a window on a display whose
screen cannot be captured otherwise (a Wayland desktop's X server).

  tools/dev/xgrab.py <window id> <out.png>        (DISPLAY names the server; the id as xdotool search prints it)
"""
import ctypes, sys
from PIL import Image

class XImage(ctypes.Structure):
    _fields_ = [('width', ctypes.c_int), ('height', ctypes.c_int), ('xoffset', ctypes.c_int), ('format', ctypes.c_int),
                ('data', ctypes.POINTER(ctypes.c_ubyte)), ('byte_order', ctypes.c_int), ('bitmap_unit', ctypes.c_int),
                ('bitmap_bit_order', ctypes.c_int), ('bitmap_pad', ctypes.c_int), ('depth', ctypes.c_int),
                ('bytes_per_line', ctypes.c_int), ('bits_per_pixel', ctypes.c_int)]

class XWindowAttributes(ctypes.Structure):
    _fields_ = [('x', ctypes.c_int), ('y', ctypes.c_int), ('width', ctypes.c_int), ('height', ctypes.c_int)] + \
               [('pad%d' % i, ctypes.c_long) for i in range(24)]

x11 = ctypes.CDLL('libX11.so.6')
x11.XOpenDisplay.restype = ctypes.c_void_p
x11.XGetImage.restype = ctypes.POINTER(XImage)
x11.XGetImage.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_uint, ctypes.c_ulong, ctypes.c_int]
x11.XGetWindowAttributes.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(XWindowAttributes)]
display = x11.XOpenDisplay(None)
if not display:
    sys.exit('no display')
window = int(sys.argv[1], 0)
attributes = XWindowAttributes()
if not x11.XGetWindowAttributes(display, window, ctypes.byref(attributes)):
    sys.exit('no such window')
# IncludeInferiors would need a GC; a plain XGetImage of a viewable window gives what is on screen in it
image = x11.XGetImage(display, window, 0, 0, attributes.width, attributes.height, 0xffffffff, 2)
if not image:
    sys.exit('XGetImage failed')
im = image.contents
raw = ctypes.string_at(im.data, im.bytes_per_line * im.height)
Image.frombuffer('RGB', (im.width, im.height), raw, 'raw', 'BGRX', im.bytes_per_line, 1).save(sys.argv[2])
print('%dx%d' % (im.width, im.height))
