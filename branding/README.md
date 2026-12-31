# Shale brand files

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="svg/banner/shale-banner-color-on-dark.svg">
  <img alt="shale" src="svg/banner/shale-banner-color-on-light.svg">
</picture>

These are the logo, icons and colors of shale, a tiling Wayland compositor for Linux. Use them if you write about shale or
package it.

## What is here

- `svg/`: one drawing per file, in `svg/mark`, `svg/badge`, `svg/emblem` and `svg/banner`.
- `png/`: the same names, plus the width in pixels.
- `favicon/`: icons for browsers and phones.
- `colors/`: `shale-colors.css`, `shale-colors.json`, and `shale-colors.ase` for Illustrator.

In the file names, `on-light` goes on a light ground and `on-dark` on a dark ground. `ink` and `white` are one color only. A
number at the end is the width in pixels.

## Which file to use

| For | File |
|---|---|
| Browser tab | `favicon/favicon.svg`, follows the light or dark mode of the browser |
| Browser tab, old browsers | `favicon/favicon.ico`, 16 to 64 px |
| Phone home screen | `favicon/apple-touch-icon.png` (180 px), `png/mark/shale-icon-dark-192.png` and `-512.png` |
| Avatar | `png/mark/shale-icon-dark-1024.png` |
| Link preview, GitHub social preview | `png/banner/shale-social-dark-1280.png`, 1280x640 |
| Top of a README or article | `svg/banner/shale-banner-color-on-light.svg` and `-on-dark.svg`, 1280x400 |
| Header, wide | `svg/banner/shale-logo-on-light.svg` and `-on-dark.svg` |
| Narrow, tall space | `svg/emblem/shale-logo-vertical-on-light.svg` |
| Small, on a busy picture | `svg/badge/shale-badge-on-dark.svg`, which has its own ground |
| Print in one color | `svg/emblem/shale-emblem-ink.svg` |
| The name only | `svg/banner/shale-wordmark-ink.svg` |

The banner is also there in `ink`, `black` and `white`, and as `transparent` without its ground. The mark, the emblem and the wide
logo also come in `ink` and `white`.

For a website, copy the favicon files to the root of the site and add this to the page head:

```html
<link rel="icon" href="/favicon.ico" sizes="32x32">
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<link rel="apple-touch-icon" href="/apple-touch-icon.png">
```

## Colors

The light value is the one for a light ground.

| Name | Light | Dark |
|---|---|---|
| teal | `#1b6381` | `#74b9d3` |
| coral | `#a8432a` | `#f89f7d` |
| gold | `#855510` | `#fac08c` |
| slate | `#46607e` | `#46607e` |
| ink | `#231f20` | |
| white | `#ffffff` | |

## Copies in the docs

`docs/brand/` has the files that docs.omega24.dev and the README use: the wide logo, `favicon.svg` as `mark.svg`, the banner in
color with round corners, and the link preview. Change both when a drawing changes.
