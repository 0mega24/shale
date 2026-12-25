#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Makes the release page of the tag that started the workflow, with the notes from stdin. A tag vX.Y.Z-rc.N is a pre-release.
From the environment: GH_TOKEN, and what GitHub sets."""
import json
import os
import sys
import urllib.error
import urllib.request

tag = os.environ['GITHUB_REF_NAME']
page = {'tag_name': tag, 'name': f'shale {tag[1:]}', 'body': sys.stdin.read(), 'prerelease': '-rc.' in tag}
request = urllib.request.Request(f'{os.environ["GITHUB_API_URL"]}/repos/{os.environ["GITHUB_REPOSITORY"]}/releases', data=json.dumps(page).encode(),
                                 headers={'Authorization': f'Bearer {os.environ["GH_TOKEN"]}', 'Accept': 'application/vnd.github+json'})
try:
    with urllib.request.urlopen(request, timeout=30) as answer:
        print(json.load(answer)['html_url'])
except urllib.error.HTTPError as error:
    sys.exit(f'GitHub answers {error.code}: {error.read().decode()[:300]}')
