// SPDX-License-Identifier: BSD-2-Clause
// Where the clips are. They are not in git on main: they are on the branch media. `make site MEDIA=<dir>` copies a folder
// of them to /media/ and sets SITE_MEDIA; without it, the pages load them from this one constant.
export const remote = 'https://raw.githubusercontent.com/0mega24/shale/media/';
export const media = process.env.SITE_MEDIA ? `${import.meta.env.BASE_URL.replace(/\/?$/, "/")}media/` : remote;
