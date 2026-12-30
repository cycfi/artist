#!/usr/bin/env python3
###############################################################################
#  Copyright (c) 2016-2026 Joel de Guzman
#
#  Distributed under the MIT License (https://opensource.org/licenses/MIT)
###############################################################################
# Runs Artist's macOS CI on a Mac, nightly: GitHub is too short of macOS
# runners. Builds and tests the tip of develop in temporary worktrees, each
# job as an Intel and as an ARM build, and records each result as a commit
# status, "local / <workflow> / <job> (<arch>)". A job that already has a
# result on that commit is not run again. Sanitize runs on Mondays only. It
# then reruns the Status job of build_test.yml's latest develop run, which
# redraws the build grid.
#
#   local_macos.py --dry-run     # list the jobs still to run
#   local_macos.py --no-report   # run them, and publish nothing
#   local_macos.py --arch ARM --only Skia --sanitize
#
# Only commits already on origin's develop are built, never a pull request's:
# those keep their macOS jobs on GitHub. The jobs mirror the workflows' macOS
# jobs: change one, change the other. Skia and Cairo come from the prebuilt
# bundles, as Homebrew has no Intel libraries here. The examples are built
# but not started, so no window opens. On an ARM Mac, the Intel builds run
# under Rosetta. Needs gh, signed in.

import argparse
import datetime
import fcntl
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO = 'cycfi/artist'
BRANCH = 'develop'
ROOT = Path(__file__).resolve().parents[2]
STEP_TIMEOUT = 3 * 60 * 60

ARCHS = {'Intel': 'x86_64', 'ARM': 'arm64'}
QUARTZ_2D = ['-DARTIST_QUARTZ_2D=ON']
SKIA = ['-DARTIST_SKIA=ON']
CAIRO = ['-DARTIST_CAIRO=ON']


def build(backend):
    return {'config': 'Release',
            'args': backend + ['-DARTIST_BUILD_EXAMPLES=ON',
                               '-DARTIST_BUILD_TESTS=ON']}


# vptr checks need RTTI, which the prebuilt Skia is built without.
UB = '-fno-sanitize=vptr -fno-sanitize-recover=undefined'


def sanitizer(names, extra, backend):
    flags = f'-fsanitize={names} {extra} -fno-omit-frame-pointer'
    env = {v: flags for v in ('CFLAGS', 'CXXFLAGS', 'OBJCXXFLAGS')}
    env |= {'LDFLAGS': f'-fsanitize={names}',
            'ASAN_OPTIONS': 'detect_leaks=0',
            'UBSAN_OPTIONS': 'print_stacktrace=1'}
    return {'config': 'RelWithDebInfo', 'env': env, 'sanitize': True,
            'args': backend + ['-DARTIST_BUILD_EXAMPLES=OFF',
                               '-DARTIST_BUILD_TESTS=ON']}


# Workflow, then the job's name. The quickest come first.
JOBS = {
    'build_test.yml': {
        'Quartz2D (macOS Clang)': build(QUARTZ_2D),
        'Cairo (macOS Clang)': build(CAIRO),
        'Skia (macOS Clang)': build(SKIA),
    },
    'sanitize.yml': {
        'ASan macOS Quartz 2D': sanitizer('address,undefined', UB, QUARTZ_2D),
        'UBSan macOS Skia': sanitizer('undefined', UB, SKIA),
        'ASan macOS Cairo': sanitizer('address,undefined', UB, CAIRO),
        'TSan macOS Quartz 2D': sanitizer('thread', '', QUARTZ_2D),
        'TSan macOS Skia': sanitizer('thread', '', SKIA),
        'TSan macOS Cairo': sanitizer('thread', '', CAIRO),
    },
}


def gh(path):
    out = subprocess.run(['gh', 'api', f'repos/{REPO}/{path}'], check=True,
                         capture_output=True, text=True).stdout
    return json.loads(out)


def git(*args):
    return subprocess.run(['git', '-C', str(ROOT), *args], check=True,
                          capture_output=True, text=True).stdout.strip()


def remaining_jobs(sha, archs, sanitize):
    statuses = gh(f'commits/{sha}/status?per_page=100')['statuses']
    done = {s['context'] for s in statuses}
    for workflow, specs in JOBS.items():
        for name, spec in specs.items():
            if spec.get('sanitize') and not sanitize:
                continue
            for arch in archs:
                context = f'local / {workflow} / {name} ({arch})'
                if context not in done:
                    yield {'context': context, 'spec': spec, 'arch': arch}


def run(command, env, log):
    command = [str(c) for c in command]
    print('+', ' '.join(command), file=log, flush=True)
    try:
        return subprocess.run(command, env=env, stdout=log, stderr=log,
                              timeout=STEP_TIMEOUT).returncode == 0
    except subprocess.TimeoutExpired:
        print('timed out', file=log, flush=True)
        return False


def build_and_test(spec, arch, source, tools, parallel, log):
    env = os.environ | {'CMAKE_OSX_ARCHITECTURES': arch} | spec.get('env', {})
    build = source / 'build'
    configure = [tools['cmake'], '-S', source, '-B', build, '-G', 'Ninja',
                 f'-DCMAKE_MAKE_PROGRAM={tools["ninja"]}',
                 f'-DCMAKE_BUILD_TYPE={spec["config"]}', *spec['args']]
    compile_ = [tools['cmake'], '--build', build, '--parallel', parallel]
    return (run(configure, env, log) and run(compile_, env, log)
            and run([tools['ctest'], '--test-dir', build,
                     '--output-on-failure'], env, log))


def run_job(item, sha, tools, parallel, log):
    temp = Path(tempfile.mkdtemp(prefix='artist_local_macos_'))
    source = temp / 'artist'
    try:
        git('worktree', 'add', '--quiet', '--detach', str(source), sha)
        subprocess.run(['git', '-C', str(source), 'submodule', 'update',
                        '--quiet', '--init', '--recursive'], check=True)
        return build_and_test(item['spec'], ARCHS[item['arch']], source,
                              tools, parallel, log)
    finally:
        git('worktree', 'remove', '--force', str(source))
        shutil.rmtree(temp, ignore_errors=True)


def report(item, sha, passed):
    subprocess.run(
        ['gh', 'api', '--silent', f'repos/{REPO}/statuses/{sha}',
         '-f', f'state={"success" if passed else "failure"}',
         '-f', f'context={item["context"]}',
         '-f', 'description=Run on a local Mac'], check=True)


def redraw():
    runs = gh('actions/workflows/build_test.yml/runs'
              f'?branch={BRANCH}&event=push&status=completed&per_page=1')
    for r in runs['workflow_runs']:
        for j in gh(f'actions/runs/{r["id"]}/jobs?per_page=100')['jobs']:
            if j['name'] == 'Status':
                subprocess.run(['gh', 'run', 'rerun', '--repo', REPO,
                                '--job', str(j['id'])], check=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dry-run', action='store_true')
    ap.add_argument('--no-report', action='store_true')
    ap.add_argument('--only', default='', help='jobs whose name contains')
    ap.add_argument('--arch', choices=ARCHS, help='Intel or ARM alone')
    ap.add_argument('--sanitize', action='store_true',
                    help='run Sanitize even if it is not Monday')
    ap.add_argument('--logs', type=Path, help='keep each job\'s log here')
    ap.add_argument('--cmake', default='cmake')
    ap.add_argument('--ninja', default='ninja')
    ap.add_argument('--parallel', default=max(1, os.cpu_count() // 2))
    args = ap.parse_args()

    cmake = shutil.which(args.cmake)
    ninja = shutil.which(args.ninja)
    if not cmake or not ninja:
        raise SystemExit('local_macos: cmake or ninja not found')
    tools = {'cmake': cmake, 'ninja': ninja,
             'ctest': str(Path(cmake).with_name('ctest'))}
    os.nice(10)

    lock = open(Path(tempfile.gettempdir()) / 'cycfi_local_macos.lock', 'w')
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        raise SystemExit('local_macos: already running')

    git('fetch', '--quiet', 'origin', BRANCH)
    sha = git('rev-parse', f'origin/{BRANCH}')
    archs = [args.arch] if args.arch else list(ARCHS)
    sanitize = args.sanitize or datetime.date.today().weekday() == 0
    items = [i for i in remaining_jobs(sha, archs, sanitize)
             if args.only in i['context']]
    if not items:
        print(f'Nothing to run: {sha[:8]} has every result')
        return
    if args.dry_run:
        for i in items:
            print(f'to run: {i["context"]} at {sha[:8]}')
        return

    logs = args.logs or Path(tempfile.mkdtemp(
        prefix='artist_local_macos_logs_'))
    logs.mkdir(parents=True, exist_ok=True)
    failed = False
    for i in items:
        name = i['context'].removeprefix('local / ').replace(' / ', '-')
        path = logs / (name.replace(' ', '_') + '.log')
        start = time.monotonic()
        with open(path, 'w') as log:
            passed = run_job(i, sha, tools, args.parallel, log)
        minutes = (time.monotonic() - start) / 60
        print(f'{"pass" if passed else "FAIL"}: {i["context"]}'
              f' ({minutes:.0f} min)' + ('' if passed else f', see {path}'),
              flush=True)
        failed |= not passed
        if passed and not args.logs:
            path.unlink()
        if not args.no_report:
            report(i, sha, passed)
    if not args.no_report:
        redraw()
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
