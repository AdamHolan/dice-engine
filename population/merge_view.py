"""Render the audit from stored measurements without rerunning timings."""
import json
from pathlib import Path

root=Path(__file__).resolve().parent
tables={k:json.loads((root/f'merge_{k}.json').read_text()) for k in ('scale','legacy','boundary')}
(root/'merge_audit.html').write_text((root/'merge_template.html').read_text().replace('__DATA__',json.dumps(tables)))
