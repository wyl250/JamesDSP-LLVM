"""Run each EEL script in a fresh process. With two runners, also compare their outputs."""
import math
import os
import subprocess
import sys
import tempfile


def close(value, expected):
    if math.isnan(expected):
        return math.isnan(value)
    if expected == 0:
        return value == 0 and math.copysign(1, value) == math.copysign(1, expected)
    return math.isclose(value, expected, rel_tol=2e-6, abs_tol=1e-7)


def values(text):
    return {key: float(val) for key, val in (item.split("=") for item in text.split())}


def run(runner, args, diagnostic):
    proc = subprocess.run([runner, *args], capture_output=True, text=True, timeout=30)
    if diagnostic:
        if proc.returncode == 1 and diagnostic in proc.stderr:
            return {}
        raise ValueError(f"expected {diagnostic!r}, got exit {proc.returncode} {proc.stderr}")
    if proc.returncode:
        raise ValueError(f"exit {proc.returncode} {proc.stderr}")
    return values(proc.stdout)


def compare(actual, expected):
    for key, value in expected.items():
        choices = value if isinstance(value, tuple) else (value,)
        if key not in actual or not any(close(actual[key], v) for v in choices):
            raise ValueError(f"{key} expected {value}, got {actual.get(key)}")


if len(sys.argv) not in (2, 3):
    sys.exit("usage: python3 check.py reference-runner [jit-runner]")
# Keep even a standalone check.py run out of the user's cache.
cache = tempfile.TemporaryDirectory(prefix="eel-cache-")
os.environ["JDSP_EEL_CACHE_DIR"] = cache.name
pattern = os.getenv("EEL_CASE", "")
if pattern:
    print(f"Running cases containing {pattern!r}")
passed = failed = 0


def test(name, args, expected, jit_expected=None, diagnostic=None):
    global passed, failed
    if pattern not in name:
        return
    reference = None
    for runner in sys.argv[1:]:
        try:
            actual = run(runner, args, diagnostic)
            if reference is None:
                compare(actual, expected)
                reference = actual
            elif jit_expected is not None:
                compare(actual, jit_expected)
            else:
                compare(actual, expected)
                compare(actual, reference)
        except (ValueError, subprocess.TimeoutExpired) as error:
            print(f"FAIL {name} ({runner}): {error}", file=sys.stderr)
            failed += 1
            return
    passed += 1


def case(name, source, check, inputs="", samples=0):
    init = ""
    if samples:
        init, source = source.split("@init")[1].split("@sample")
    expected = values(check)
    args = [str(samples), init, source, *inputs.split(), *expected]
    test(name, args, expected)


# Adapted from the arithmetic, control flow, math, namespace and LiveProg lab fixtures.
case("arithmetic", """
add = 1.25 + 2.75;
divide = 7 / 2;
power = 2 ^ 3;
modulo = 7 % 3;
""",
     "add=4 divide=3.5 power=8 modulo=1")
case("basic", """
left = 1.25;
right = 2.75;
sum = left + right;
difference = left - right;
product = left * right;
quotient = right / left;
compound = 0;
compound += sum;
compound_sub = 10; compound_sub -= 3;
compound_mul = 2; compound_mul *= 4;
compound_div = 8; compound_div /= 2;
power = 2 ^ 3;
compound_power = 2; compound_power ^= 3;
""",
     "sum=4 difference=-1.5 product=3.4375 quotient=2.2 compound=4 compound_sub=7 "
     "compound_mul=8 compound_div=4 power=8 compound_power=8")
case("control", """
index = 0;
total = 0;
loop(5, total += index; index += 1;);
while(index < 7) ( total += index; index += 1; );
short_circuit_side_effect = 0;
0 && (short_circuit_side_effect = 1);
1 || (short_circuit_side_effect = 2);
branch = total == 21 ? 1 : 0;
""",
     "index=7 total=21 short_circuit_side_effect=0 branch=1")
case("branches", """
near_equal = left == right;
far_apart = left != right;
less_than = left < right;
greater_equal = left >= right;
exact_equal = left === right;
exact_not_equal = left !== right;
less_equal = left <= right;
greater_than = right > left;
short_and = small && (side = 1);
short_or = large || (side = 2);
selected = large ? (choice = 3) : (choice = 9);
tiny_truth = !!small;
""",
     "near_equal=1 far_apart=0 less_than=1 greater_equal=0 exact_equal=0 exact_not_equal=1 "
     "less_equal=1 greater_than=1 short_and=0 short_or=1 side=0 selected=3 choice=3 "
     "tiny_truth=0", "left=1 right=1.000005 small=0.000001 large=1")
case("truth-threshold", "eq=a==0; truth=!!a; tiny=!!small;",
     "eq=0 truth=1 tiny=0", "a=0.00001 small=0.000009")
case("bitwise", """
bit_and = left & right;
bit_or = left | right;
bit_xor = left ~ right;
modulo = left % right;
zero_divisor = left % 0;
negative_modulo = (0 - left - 1) % right;
shift_left = left << right;
shift_right = (0 - left) >> 1;
shift_count_wrap = left << 33;
compound_mod = 7; compound_mod %= 4;
compound_and = 7; compound_and &= 3;
compound_or = 6; compound_or |= 1;
compound_xor = 7; compound_xor ~= 3;
""",
     "bit_and=2 bit_or=7 bit_xor=5 modulo=0 zero_divisor=0 negative_modulo=-1 shift_left=48 "
     "shift_right=-3 shift_count_wrap=12 compound_mod=3 compound_and=3 compound_or=7 "
     "compound_xor=4", "left=6 right=3")
case("math", """
input=0.5; negative=-3; positive=4; other=1;
sine=sin(input); cosine=cos(input); tangent=tan(input);
asine=asin(input); acosine=acos(input); atangent=atan(input); atangent2=atan2(positive,input);
sinh_value=sinh(input); cosh_value=cosh(input); tanh_value=tanh(input); asinh_value=asinh(input);
acosh_value=acosh(positive); atanh_value=atanh(input); square_root=sqrt(positive);
log_value=log(positive); log10_value=log10(positive); exp_value=exp(input); power=pow(input,2);
hypotenuse=hypot(3,4); rounded=round(1.5); floored=floor(-1.5); ceiled=ceil(1.5);
absolute=abs(negative); minimum=min(input,other); maximum=max(input,other); square=sqr(input);
exp_integral=expint(input); exp_integral_fast=expintFast(input); inverse_sqrt=invsqrt(positive);
sign_negative=sign(negative); sign_zero=sign(0); sign_positive=sign(positive); inverse_sqrt_fast=invsqrtFast(positive);
""",
     "sine=0.47942555 cosine=0.87758255 tangent=0.546302497 asine=0.52359879 "
     "acosine=1.04719758 atangent=0.463647604 atangent2=1.44644129 sinh_value=0.521095276 "
     "cosh_value=1.12762594 tanh_value=0.462117165 asinh_value=0.481211841 "
     "acosh_value=2.06343699 atanh_value=0.549306154 square_root=2 log_value=1.38629436 "
     "log10_value=0.60206002 exp_value=1.64872122 power=0.25 hypotenuse=5 rounded=2 "
     "floored=-2 ceiled=2 absolute=3 minimum=0.5 maximum=1 square=0.25 "
     "exp_integral=0.553431511 exp_integral_fast=0.559773624 inverse_sqrt=0.5 "
     "sign_negative=-1 sign_zero=0 sign_positive=1 inverse_sqrt_fast=0.499153584")

case("function", """
function square(value) ( value * value; );
result = square(input);
""",
     "result=25", "input=5")
case("local", """
function accumulate(value) local(total) ( total += value; total; );
first = accumulate(input);
second = accumulate(input);
""",
     "first=2 second=4", "input=2")
case("instance", """
scale=3;
shared=0;
function accumulate(x) instance(total) (
    shared += x;
    total += x*scale;
    total;
);
first=a.accumulate(2);
second=b.accumulate(4);
third=a.accumulate(1);
""",
     "first=6 second=12 third=9 shared=7 a.total=9 b.total=12")
case("local-instance", """
function bump(n) instance(a) local(b) ( a+=n; b+=2; a+b; );
p=x.bump(3); q=y.bump(10); r=x.bump(1);
""",
     "p=5 q=14 r=10 x.a=4 y.a=10")
case("alias-value", """
function f(ns*) (ns+=3; ns;);
a=1; b=5; x=f(a); y=f(b); z=f(a);
""", "a=7 b=8 x=4 y=8 z=7")
case("alias-namespace", """
function f(ns*) (ns+=1; ns.value+=ns; ns.value;);
a.value=10; a=1; b.value=20; b=8; x=f(a); y=f(b); z=f(a);
""", "x=12 y=29 z=15 a=3 b=9 a.value=15 b.value=29")
case("namespace-forward", """
function f(ns*) (ns.value+=3; ns.value;);
function g(root*) (f(root.child););
a.child.value=1; b.child.value=5; x=g(a); y=g(b); z=g(a);
""", "a.child.value=7 b.child.value=8 x=4 y=8 z=7")
case("byref", """
function writeback(target*) ( target=7; target; );
a.value=1; result=writeback(a.value);
""",
     "result=7 a.value=7")
case("namespace-pointer", "function add(t*,n) (t.value+=n;); a.value=3; result=add(a,7);",
     "a.value=10 result=10")
case("return-pointer", "function choose(v) (v ? a : b;); a=1; b=2; choose(1)=7; choose(0)*=3;",
     "a=7 b=6")
case("conditional-pointer", "x=1; y=2; (x<y?x:y)=7; (x<y?x:y)+=3;",
     "x=7 y=5")

minmax = "minimum=min(a,b); maximum=max(a,b); min(a,b)=13;"
case("min-lvalue", minmax, "minimum=2 maximum=9 a=13 b=9", "a=2 b=9")
case("min-tie-writeback", minmax, "minimum=2 maximum=2 a=2 b=13", "a=2 b=2")
for a, b in [("nan", "4"), ("4", "nan"), ("-0", "0"), ("0", "-0")]:
    # Fast math permits either operand for NaN or a signed-zero tie. Writeback stays exact.
    ref = values(f"minimum={a} maximum={a} a={a} b=13")
    either = (float(a), float(b))
    test(f"minmax-{a}-{b}", ["0", "", minmax, f"a={a}", f"b={b}", *ref],
         ref, dict(ref, minimum=either, maximum=either))

case("variables", "gAiN=GaIn+2; r=GAIN; gain+=3;",
     "gAiN=2 GaIn=0 r=0 gain=8", "gain=5")
case("reserved-names", "__eel_ram=77; __eel_vm_context=99; result=__eel_ram+__eel_vm_context;",
     "result=176 __eel_ram=77 __eel_vm_context=99")
# Cross the original variable table allocation boundary (8 blocks of 64).
case("many-variables", "".join(f"v{i}={i};" for i in range(520)) + "result=v1+v519;",
     "v1=1 v519=519 result=520")
params = ",".join(f"p{i}" for i in range(40))
args = ",".join(str(i + 1) for i in range(40))
case("max-parameters", f"function wide({params}) (p0+p39;); r=wide({args});", "r=41")

case("liveprog", """
slider1:2<0,4>Gain
@init
gain = slider1;
sample_count = 0;
@sample
spl0 *= gain;
spl1 *= gain;
sample_count += 1;
""",
     "spl0=6 spl1=-6 sample_count=3", "slider1=2", samples=3)
case("common-local", """
@init
function accumulate(step) local(total) ( total += step; total; );
init_result = accumulate(1);
@sample
sample_result = accumulate(1);
""",
     "init_result=1 sample_result=3", samples=3)
case("sample-state", """
@init
sum=slider1; buf[0]=srate/1000;
@sample
sum+=spl0; buf[0]+=spl1; spl0+=sum; spl1=buf[0];
""",
     "sum=12 spl0=16 spl1=38", "slider1=2", samples=4)

# Two nested Hadamard mixers adapted from hadamVerb.original.eel.
case("hadamard", """
@init
function mix() instance(x0 x1 x2 x3 y0 y1 y2 y3) local(x01 x23) (
  x01=x0+x1; x23=x2+x3; y0=x01+x23; y2=x01-x23;
  x01=x0-x1; x23=x2-x3; y1=x01+x23; y3=x01-x23;
 );
function process(a b) instance(x0 x1 x2 x3 y0 y1) (
  x0=a; x1=b; x2=y0*0.5; x3=y1*0.25; this.mix();
 );
@sample
h1.process(spl0,spl1); h2.process(h1.y1,h1.y3); spl0=h2.y0; spl1=h2.y1;
""", "spl0=142.022858 spl1=52.0141754 h1.y0=13.5019217 h1.y1=31.0010796 "
     "h2.y2=-14.0228653 h2.y3=-56.0098572", samples=16)

case("ram", """
buffer[0] = 2.5;
buffer[3] = 15;
result = buffer[0] + buffer[3];
""",
     "result=17.5")
case("ram-index", "i=3; offset=10; offset[i]=2; offset[i]+=5; a=offset[3]; b=0[13];",
     "a=7 b=7")
case("ram-overlap", "buf[0]=3; buf[1]=4; buf[2]=5; memcpy(1,0,3); a=buf[1]; b=buf[2]; c=buf[3];",
     "a=3 b=4 c=5")
case("ram-limit", """
a=buf[16777215]; memset(16777214,4,8); buf[16777215]+=3;
memcpy(8,16777214,6); b=buf[8]; c=buf[9]; d=buf[10];
""",
     "a=0 b=4 c=7 d=0")
case("fft-complex", """
b=64; b[0]=1; b[2]=0.5; fft(b,16); fft_permute(b,16);
dc=b[0]; ny=b[16]; imag=b[9]; fft_ipermute(b,16); ifft(b,16); x=b[0]; y=b[2];
""", "dc=1.5 ny=0.5 imag=-0.5 x=16 y=8")
case("fft-real", """
buf[0]=1; fft_real(0,16); a=buf[0]; b=buf[1]; c=buf[14];
ifft_real(0,16); e=buf[0]; f=buf[2];
""", "a=2 b=2 c=2 e=32 f=0")
case("matrix", """
m=32; m[0]=4; m[1]=7; m[2]=2; m[3]=6; d=det(m,2,2); r=rank(m,2,2);
transpose(m,2,2,64); p=0[65]; q=0[66];
inv(m,2,2,80); i0=0[80]; i1=0[81]; i2=0[82]; i3=0[83];
""", "d=10 r=2 p=2 q=7 i0=0.6 i1=-0.7 i2=-0.2 i3=0.4")
case("string", """
s=""; ok=sprintf(s,"%s-%d","ab",42); n=strlen(s);
m=strcmp(s,"ab-42"); q=stricmp(s,"AB-42"); k=match("ab-%d",s,num);
""", "ok=1 n=5 m=0 q=0 k=1 num=42")
case("hpfloat", 'x=xFloatF(1.5); y=xFloatS("2.25"); result=xF2f32(xAdd(x,y));', "result=3.75")
# A memory-only WAV round trip also covers host-initialized resampling tables.
wav = '''
buf[16]=1; s=""; written=writeWavToBase64String(s,1,24000,64,0);
dst=128; read=decodeWavFromMemory(s,ch,fs,n,dst); a=dst[16]; b=dst[32]; c=dst[33];
'''
case("wav-memory", wav, "written=1 read=1 ch=1 fs=24000 n=64 a=1 b=0 c=0")
case("wav-resample", wav, "written=1 read=1 ch=1 fs=48000 n=128 "
     "a=-0.0188474152 b=0.979835391 c=0.636239886", "fs=48000")
case("builtins", """
fixed_length=strlen("abc");
vm_only_size=stftStructSize(0);
fixed_compare=strcmp("abc","abc");
fixed_limit=strncmp("abc","abd",2);
buffer[0]=3; buffer[1]=-7; buffer[2]=4; max_abs=maxVec(0,3);
format_status=sprintf("","value=%d",7);
reset_status=resetSysMemRegion(1);
buffer[8]=0; memset(buffer[8],0.5,4); pointer_value=buffer[0];
""",
     "fixed_length=3 vm_only_size=24 fixed_compare=0 fixed_limit=0 max_abs=-7 "
     "format_status=1 reset_status=0 pointer_value=0.5")
case("eval-dynamic", "s=\"\"; sprintf(s,\"x+=%d;\", step); ok=eval(s);",
     "ok=1 x=5", "step=3 x=2")
case("eval-recovery", "a=5; ok=eval(\"a+=7; b=2*a;\"); bad=eval(\"x=(;\"); next=eval(\"a+=3;\");",
     "ok=1 bad=0 a=15 b=24 next=1")

# rand() has a fixed seed and process-global state, including zero-amplitude calls.
case("random-sequence", "r1=rand(1); r2=rand(-2); r3=rand(0); r4=rand(1);",
     "r1=0.227725506 r2=0.681488395 r3=0 r4=0.949593067")
case("random-fresh", "x=rand(1);", "x=0.227725506")
case("random-twist", "loop(625, r=rand(1););", "r=0.687638581")
# The interpreter shares its RNG between VMs. The JIT gives each VM its own stream.
sums = "sum0=2 sum1=6 sum2=4 sum3=12 "
test("random-vms", ["--interleave"],
     values(sums + "r0=0.227725506 r1=0.340744197 r2=0.893651783 r3=0.949593067"),
     values(sums + "r0=0.227725506 r1=0.227725506 r2=0.340744197 r3=0.340744197"))
test("compile-only", ["--compile", 'printf("must not run");'], {})
test("compile-error", ["--compile", "x=(;"], {}, diagnostic="syntax error")
test("error-syntax", ["0", "", "x=(;"], {}, diagnostic="syntax error")
test("error-function", ["0", "", "x=notafunction(4);"], {}, diagnostic="'notafunction' undefined")
test("error-arity", ["0", "", "x=sin(1,2);"], {}, diagnostic="'sin' needs 1 parms")

cache.cleanup()
if not passed and not failed:
    sys.exit("no tests matched EEL_CASE")
print(f"{passed} passed, {failed} failed ({len(sys.argv)-1} runner(s))")
sys.exit(bool(failed))
