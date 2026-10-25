import sys,os
sys.path.insert(0,'/home/abdullah/projects/Virtual_ZedBoard_Lab/scripts')
import lab
lab.prctl(36,1)
real=lab.preflight
def broken(*a,**k):
 d=real(*a,**k);d["profiles"]["pl"]["args"] += ["--worker","/nonexistent/vzlab-worker"];return d
lab.preflight=broken
sys.argv=['lab.py', '--build', '/home/abdullah/projects/Virtual_ZedBoard_Lab/build/launch-ubsan', '--headless', '--output', '/home/abdullah/projects/Virtual_ZedBoard_Lab/docs/validation/launch/full-attempt4/ubsan/launch/partial-start-1792957894194772861/run']
sys.exit(lab.main())
