"""ENV1a offline comparison view. The caller supplies all observations."""
import json
from pathlib import Path


def render(data):
    """Embed JSON as inert text, including any literal HTML in supplied labels."""
    if data['version'] != 1 or not data['cases'] or len(data['maps']) != len(data['cases']):
        raise ValueError('expected ENV1a v1 cases with parallel maps')
    payload = json.dumps(data, sort_keys=True, separators=(',', ':'), allow_nan=False)
    template = Path(__file__).with_name('atlas_template.html').read_text(encoding='utf-8')
    return template.replace('@@DATA@@', payload.replace('<', r'\u003c'))
