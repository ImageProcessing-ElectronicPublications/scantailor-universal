#!/bin/bash
# Usage: pdf-smoke.sh <scantailor-universal-cli>
# The CLI processes a one-page PDF, so that a package without PDF support fails the job.
set -euo pipefail
cli="$1"
work=$(mktemp -d)
python3 - "$work/test.pdf" <<'EOF'
import sys
text = b"BT /F1 48 Tf 72 600 Td (ScanTailor PDF test) Tj ET"
objs = [
    b"<< /Type /Catalog /Pages 2 0 R >>",
    b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
    b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>",
    b"<< /Length %d >>\nstream\n" % len(text) + text + b"\nendstream",
    b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
]
out = bytearray(b"%PDF-1.4\n")
offsets = []
for i, body in enumerate(objs, 1):
    offsets.append(len(out))
    out += b"%d 0 obj\n" % i + body + b"\nendobj\n"
xref = len(out)
out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objs) + 1)
for off in offsets:
    out += b"%010d 00000 n \n" % off
out += b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(objs) + 1, xref)
open(sys.argv[1], "wb").write(out)
EOF
mkdir -p "$work/out"
QT_QPA_PLATFORM=offscreen "$cli" --output-dpi=300 "$work/test.pdf" "$work/out"
ls -l "$work/out"
ls "$work/out"/*.tif > /dev/null
echo "PDF input works."
