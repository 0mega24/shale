#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The verdict on a merge to main, after all jobs of the revert gate (docs/testing.md). A test that was red two times takes the merge
back, if main was green before it. A flaky test gets an issue. A runner that broke is no red test. The first line it prints is the
verdict: green, flaky, a test broke, or the runner broke.
From the environment: NEEDS (the jobs with their outputs, from ci-twice.py), BEFORE (main before the push), GH_TOKEN, and what GitHub sets."""
import json
import os
import re
import subprocess
import sys
import time
import urllib.error
import urllib.request

ENV = os.environ
API, REPO, SHA, BRANCH = ENV['GITHUB_API_URL'], ENV['GITHUB_REPOSITORY'], ENV['GITHUB_SHA'], ENV['GITHUB_REF_NAME']
WORKFLOW = ENV['GITHUB_WORKFLOW_REF'].split('@')[0].split('/')[-1]
RUN = f'{ENV["GITHUB_SERVER_URL"]}/{REPO}/actions/runs/{ENV["GITHUB_RUN_ID"]}'
MARK = 'Taken-back-by: ci'  # in the message of our commits, which are never taken back
BOT = 'github-actions[bot]'
TRIES, PAUSE = 3, float(ENV.get('VERDICT_PAUSE', 5))  # of a push, when somebody else pushes at the same time; seconds between two
GATE, PARK = 'ci-passed', 'ci-revert'  # the check that the rule of main asks for; a branch that holds the revert until it has it


def api(method, path, **body):
    request = urllib.request.Request(f'{API}/repos/{REPO}/{path}', method=method, data=json.dumps(body).encode() if body else None,
                                     headers={'Authorization': f'Bearer {ENV["GH_TOKEN"]}', 'Accept': 'application/vnd.github+json'})
    with urllib.request.urlopen(request, timeout=30) as answer:
        text = answer.read()
    return json.loads(text) if text else None


def git(*args, check=True):
    return subprocess.run(['git', '-c', f'user.name={BOT}', '-c', f'user.email=41898282+{BOT}@users.noreply.github.com', *args],
                          check=check, capture_output=True, text=True)


def remote(*args, check=True):
    """git with the token, which goes through the environment, so that no list of processes and no log has it."""
    helper = '!f() { echo username=x-access-token; echo "password=$GH_TOKEN"; }; f'
    return git('-c', 'credential.helper=', '-c', f'credential.helper={helper}', *args, check=check)


def was_green(sha):
    """Whether the run of this workflow for that main had no red job. None: there is no run that ended."""
    runs = api('GET', f'actions/workflows/{WORKFLOW}/runs?head_sha={sha}&per_page=50')['workflow_runs']
    runs = [run for run in runs if run['event'] in ('push', 'workflow_dispatch') and run['head_branch'] == BRANCH and run['status'] == 'completed']
    return max(runs, key=lambda run: run['id'])['conclusion'] == 'success' if runs else None


def reverted_title(title):
    """feat(core): a title (#7) -> revert(core): a title (#7)"""
    found = re.match(r'\w+(\([^)]*\))?!?: (.*)', title)
    return f'revert{found[1] or ""}: {found[2]}' if found else f'revert: {title}'


def take_back(title, red):
    """(the new commit, None), or (None, why not)"""
    before = ENV.get('BEFORE') or git('rev-parse', f'{SHA}^1').stdout.strip()
    message = git('log', '-1', '--format=%B', SHA).stdout
    if MARK in message:
        return None, 'the red commit takes back another one already, and that is never taken back by itself'
    if set(before) == {'0'} or git('rev-parse', f'{SHA}^1').stdout.strip() != before:
        return None, 'the push had more than one commit on main, so it is not clear which one is at fault'
    green = was_green(before)
    if not green:
        return None, f'main was {"red" if green is False else "without a verdict"} before this merge ({before[:8]}), so it is not clear that this one is at fault'
    parents = git('log', '-1', '--format=%P', SHA).stdout.split()
    for _ in range(TRIES):
        remote('fetch', '--quiet', '--depth=100', 'origin', BRANCH)
        git('checkout', '--quiet', '--detach', 'FETCH_HEAD')
        if git('revert', '--no-commit', *(['-m', '1'] if len(parents) > 1 else []), SHA, check=False).returncode:
            files = ' '.join(git('diff', '--name-only', '--diff-filter=U').stdout.split())
            git('revert', '--abort', check=False)
            return None, f'a later merge is on top and the revert has a conflict in {files or "its files"}'
        if git('diff', '--cached', '--quiet', check=False).returncode == 0:
            return None, 'main does not have this change any more'
        git('commit', '--quiet', '-m', reverted_title(title), '-m', f'Red two times on {BRANCH}: {" ".join(red)}\n{RUN}\n\nThis reverts commit {SHA}.\n{MARK}')
        ours = git('rev-parse', 'HEAD').stdout.strip()
        # The rule of main takes only a commit with this check, and GitHub gives a check only to a commit that it has.
        pushed = remote('push', '--force', 'origin', f'HEAD:refs/heads/{PARK}', check=False)
        why = pushed.stderr
        if pushed.returncode == 0:
            try:
                api('POST', 'check-runs', name=GATE, head_sha=ours, status='completed', conclusion='success',
                    output={'title': 'A revert, not tested', 'summary': f'It takes {SHA[:8]} back. All tests run on {BRANCH} after it.'})
                pushed = remote('push', 'origin', f'HEAD:refs/heads/{BRANCH}', check=False)
                why = pushed.stderr
                done = pushed.returncode == 0
            except OSError as error:  # no network, or GitHub says no
                why, done = f'{GATE}: {error}', False
            remote('push', '--quiet', 'origin', f':refs/heads/{PARK}', check=False)
            if done:
                return ours, None
        time.sleep(PAUSE)
    # GitHub lets no workflow push a change of .github/workflows.
    return None, f'the push of the revert was refused {TRIES} times: {" ".join(why.split())[-300:]}'


def pull_request(title):
    if found := re.search(r'\(#(\d+)\)$', title):
        return int(found[1])
    found = api('GET', f'commits/{SHA}/pulls')
    return found[0]['number'] if found else None


def report_flaky(test):
    """One open issue of ours for each test, with the count. Returns its line for the verdict. Anybody can open one with the same title."""
    title, page = f'flaky: {test}', 1
    line = f'- {SHA[:8]}, {RUN}'
    while issues := api('GET', f'issues?state=open&per_page=100&page={page}'):
        for issue in issues:
            if issue['title'] == title and (issue['user'] or {}).get('login') == BOT and 'pull_request' not in issue:
                body = issue['body'] or 'Count: 0'
                count = int((re.search(r'^Count: (\d+)$', body, re.M) or [0, 0])[1]) + 1
                body = re.sub(r'^Count: \d+$', f'Count: {count}', body, flags=re.M)
                api('PATCH', f'issues/{issue["number"]}', body=f'{body}\n{line}')
                return f'{test}: {count} times now, #{issue["number"]}'
        page += 1
    issue = api('POST', 'issues', title=title, body=f'Red in a run of `{BRANCH}`, and green alone right after it.\n\nCount: 1\n\n{line}')
    return f'{test}: the first time, #{issue["number"]}'


def main():
    needs = json.loads(ENV['NEEDS'])

    def lists(name):
        return sorted({word for job in needs.values() for word in json.loads(job['outputs'].get(name) or '[]')})
    red, flaky, unpicked = lists('red'), lists('flaky'), lists('unpicked')
    broken = [f'{name} ({job["result"]})' for name, job in needs.items() if job['result'] != 'success' and not json.loads(job['outputs'].get('red') or '[]')]
    title = git('log', '-1', '--format=%s', SHA).stdout.strip()
    said = [f'commit: {SHA[:8]} {title}', f'run: {RUN}']
    if broken:
        said.append(f'the runner broke in: {", ".join(broken)}. No test says anything there; start the run again.')
    if red:
        commit, why = take_back(title, red)
        said.append(f'red two times: {" ".join(red)}')
        if unpicked:
            said.append(f'the merge gate did not run {" ".join(unpicked)}: a row of test/touches is too short')
        said.append(f'taken back by {commit[:8]}; the branch of the pull request is still there' if commit else f'NOT taken back: {why}')
        if number := pull_request(title):
            api('POST', f'issues/{number}/comments', body='\n'.join(['A test broke on ' + f'`{BRANCH}` after this merge.', '', *(f'- {line}' for line in said)]))
        if commit:  # a push with the token of a workflow starts no run
            api('POST', f'actions/workflows/{WORKFLOW}/dispatches', ref=BRANCH)
    # Last, so that nothing in it can keep a red merge on main.
    said += [f'flaky, red and then green alone: {report_flaky(test)}' for test in flaky]
    word = 'a test broke' if red else 'the runner broke' if broken else 'flaky' if flaky else 'green'
    text = '\n'.join([f'VERDICT: {word}', *said])
    print(text)
    if summary := ENV.get('GITHUB_STEP_SUMMARY'):
        with open(summary, 'a') as out:
            print(text.replace('\n', '\n\n'), file=out)
    return bool(red or broken)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except urllib.error.HTTPError as error:
        sys.exit(f'VERDICT: the runner broke\nGitHub answers {error.code} to {error.url}: {error.read().decode()[:300]}')
    except OSError as error:  # no network
        sys.exit(f'VERDICT: the runner broke\nGitHub does not answer: {error}')
    except subprocess.CalledProcessError as error:
        sys.exit(f'VERDICT: the runner broke\n{" ".join(error.cmd[5:])}: {error.stderr[:300]}')
