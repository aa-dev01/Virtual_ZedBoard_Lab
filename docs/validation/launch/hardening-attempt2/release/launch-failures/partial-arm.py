import sys
sys.path.insert(0,'/home/abdullah/projects/Virtual_ZedBoard_Lab/scripts')
import lab
lab.prctl(36,1)
real=lab.preflight
def broken(*a,**k):
 d=real(*a,**k);d["profiles"]["bare"]["args"] += ["--worker","/nonexistent/vzlab-worker"];return d
lab.preflight=broken
sys.argv=['lab.py', '--build', '/home/abdullah/projects/Virtual_ZedBoard_Lab/build/launch-release', '--profile', 'bare', '--backend', 'x11', '--output', '/home/abdullah/projects/Virtual_ZedBoard_Lab/docs/validation/launch/hardening-attempt2/release/launch-failures/partial-arm']
sys.exit(lab.main())
