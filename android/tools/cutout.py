import sys, numpy as np
from PIL import Image, ImageFilter
from scipy import ndimage
src, dst, size = sys.argv[1], sys.argv[2], int(sys.argv[3])
tinted = float(sys.argv[4]) if len(sys.argv) > 4 else 0  # also treat coloured shadows (reflections) below this saturation as background
im = Image.open(src).convert('RGB'); a = np.asarray(im).astype(float)
lum = a.mean(2); sat = (a.max(2) - a.min(2)) / np.maximum(a.max(2), 1)
bgish = ((sat < .10) & (lum > 150)) | ((sat < .28) & (lum > 195)) | ((sat < tinted) & (lum > 120))  # background, shadows, reflections
lab, n = ndimage.label(bgish)
border = set(np.unique(np.concatenate([lab[0], lab[-1], lab[:, 0], lab[:, -1]]))) - {0}
region = np.isin(lab, list(border))
bg = np.median(a[region], axis=0).mean()
alpha = np.where(region, np.clip((bg - lum) / 90, 0, .45), 1.0)   # shadows stay as faint dark shade
rgb = np.where(region[..., None], 0, a)
# soften the cut edge a little
soft = np.asarray(Image.fromarray((alpha * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.2))).astype(float) / 255
alpha = np.where(region, soft, np.maximum(alpha, soft))
out = Image.fromarray(np.dstack([rgb, alpha * 255]).astype(np.uint8), 'RGBA')
bbox = out.getchannel('A').point(lambda v: 255 if v > 20 else 0).getbbox()
out = out.crop(bbox); out.thumbnail((size, size), Image.LANCZOS)
out.save(dst, 'WEBP', quality=85, method=6)
prev = Image.new('RGBA', out.size, (23, 33, 42, 255)); prev.alpha_composite(out); prev.convert('RGB').save(dst + '.preview.png')
print(dst, out.size, 'background', round(bg), 'removed', round(100 * region.mean()), '%')
