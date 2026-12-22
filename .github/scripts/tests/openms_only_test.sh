#!/usr/bin/env bash
set -euo pipefail
python3 - <<'PY'
import yaml

for filename in ['.github/workflows/ci.yml', '.github/workflows/windows.yml']:
    with open(filename) as handle:
        workflow = yaml.safe_load(handle)
    inputs = workflow[True]['workflow_dispatch']['inputs']
    assert inputs['openms_only']['type'] == 'boolean', filename
    assert inputs['openms_ref']['type'] == 'string', filename

    build = workflow['jobs']['openms-build']
    if filename.endswith('/ci.yml'):
        assert build['if'] == "(needs.version.outputs.code != 'false' || (github.ref == 'refs/heads/main' && inputs.openms_only)) && needs.version.outputs.promote != 'true'", filename
    else:
        assert build['if'] == "(needs.version.outputs.code != 'false' || (github.ref == 'refs/heads/main' && inputs.openms_only)) && needs.version.outputs.promote != 'true'", filename
    assert build['needs'] == ['version'], filename
    assert 'inputs.openms_ref' in build['env']['OPENMS_REF'], filename
    assert build['env']['OPENMS_DEPENDENCY_PRODUCER'], filename
    text = yaml.dump(build)
    assert '${{ !env.OPENMS_DEPENDENCY_PRODUCER || inputs.openms_only }}' in text, filename
    assert '&& env.OPENMS_DEPENDENCY_PRODUCER' in text, filename
    assert "needs.version.outputs.promote != 'true'" in build['if'], filename
    names = [step.get('name', '') for step in build['steps']]
    assert 'Require a full OpenMS commit' in names, filename
    assert 'Export the conda environment (the test job installs this list)' in names, filename
    assert 'Verify the OpenMS install' in names, filename
    assert 'Stage the OpenMS install for the deps release (main pushes)' in names, filename
    assert 'Configure FASTag' not in names, filename
    assert 'Configure' not in names, filename
    assert 'Build' not in names, filename

    deps = workflow['jobs']['deps-openms']
    assert 'inputs.openms_only' in deps['if'], filename
    assert "github.ref == 'refs/heads/main'" in deps['if'], filename
    assert 'openms-build' in deps['needs'], filename

    for job_name, job in workflow['jobs'].items():
        text = yaml.dump(job)
        if 'PREBUILT_ALLOW_UNPINNED' in text:
            assert job_name in {'openms-build', 'deps-openms', 'build-linux-x64', 'build-linux-arm64', 'build-macos', 'windows-x64'}, (filename, job_name)

    if filename.endswith('/ci.yml'):
        assert workflow['jobs']['test']['needs'] == ['version', 'openms-build']
        assert workflow['jobs']['test-macos']['needs'] == ['version', 'openms-build']
        for name in ['build-linux-x64', 'build-linux-arm64', 'build-macos']:
            assert workflow['jobs'][name]['needs'] == ['version', 'openms-build']
    else:
        assert workflow['jobs']['windows-x64-test']['needs'] == ['version', 'openms-build']
        assert workflow['jobs']['windows-x64']['needs'] == ['version', 'openms-build']
        assert "needs.version.outputs.code != 'false'" in workflow['jobs']['windows-x64']['if']

    changes = next(step for step in workflow['jobs']['version']['steps'] if step.get('id') == 'changes')
    assert '[ "$OPENMS_ONLY" = true ] && code=false' in changes['run'], filename
    assert 'SOURCE_DATE_EPOCH' in open('.github/scripts/build-openms.sh').read(), filename
    assert 'SOURCE_DATE_EPOCH' in open('.github/scripts/build-openms-windows.sh').read(), filename
    assert '__DATE__' in open('.github/scripts/build-openms-windows.sh').read(), filename
    assert 'static const std::string result = std::string(__DATE__) + ", " + __TIME__;' in open('.github/scripts/build-openms-windows.sh').read(), filename
    text = yaml.dump(next(step for step in workflow['jobs']['version']['steps'] if step.get('name') == 'Validate dependency-only inputs'))
    assert '&& \'true\'' in text, filename
    assert '|| \'\'' in text, filename

print('openms_only_test: trusted main-only dependency builds, pinned consumers, serial build/test jobs')
PY
