#!/usr/bin/env python3
"""Persistent warm symbolic maths, step-by-step algebra, Z3 SMT, and gmpy2 daemon."""
import json
import os
import socket
import threading
import sympy as sp

try:
    import gmpy2
except Exception:
    gmpy2 = None

try:
    import z3
except Exception:
    z3 = None

try:
    import capstone
except Exception:
    capstone = None

SOCK_PATH = "/tmp/lilith_maths_daemon.sock"


def build_steps(expr_obj, sym, op):
    steps = [f"Input: {sp.sstr(expr_obj)}"]
    if op == "diff":
        deriv = sp.diff(expr_obj, sym)
        steps.append(f"Apply differentiation rules wrt {sym}: d/d{sym}({expr_obj}) = {deriv}")
        simp = sp.simplify(deriv)
        if simp != deriv:
            steps.append(f"Simplify: {simp}")
        return steps, simp
    if op == "integrate":
        integ = sp.integrate(expr_obj, sym)
        steps.append(f"Antiderivative wrt {sym}: ∫({expr_obj}) d{sym} = {integ} + C")
        simp = sp.simplify(integ)
        if simp != integ:
            steps.append(f"Simplify: {simp} + C")
        return steps, simp
    if op == "factor":
        fac = sp.factor(expr_obj)
        steps.append(f"Factor polynomial: {fac}")
        return steps, fac
    if op == "solve" or op == "steps":
        poly = sp.Poly(expr_obj, sym) if expr_obj.is_polynomial(sym) else None
        if poly is not None and poly.degree() == 2:
            a, b, c = poly.all_coeffs()
            disc = sp.simplify(b**2 - 4 * a * c)
            steps.append(f"Quadratic coefficients: a={a}, b={b}, c={c}")
            steps.append(f"Discriminant Δ = b² - 4ac = ({b})² - 4({a})({c}) = {disc}")
            roots = sp.solve(expr_obj, sym)
            steps.append(f"Quadratic formula ({sym} = (-b ± √Δ)/(2a)) -> {roots}")
            return steps, roots
        fac = sp.factor(expr_obj)
        if fac != expr_obj:
            steps.append(f"Factored form: {fac} = 0")
        sols = sp.solve(expr_obj, sym)
        steps.append(f"Exact solutions for {sym}: {sols}")
        return steps, sols
    res = sp.simplify(expr_obj)
    steps.append(f"Simplified: {res}")
    return steps, res


def handle_request(payload: dict) -> str:
    op = str(payload.get("op", "simplify")).strip().lower()
    raw_expr = str(payload.get("expr", "")).strip()
    var_names = [v.strip() for v in str(payload.get("vars", "x")).split(",") if v.strip().isidentifier()]
    if not var_names:
        var_names = ["x"]
    local_syms = {name: sp.Symbol(name) for name in var_names}
    primary = local_syms[var_names[0]]

    if op == "z3_solve":
        if z3 is None:
            return "z3-solver not installed in Proot"
        # Safe linear/modular system format: comma-separated equations over Int/BitVec vars
        eqs = [e.strip() for e in raw_expr.split(";") if e.strip()]
        solver = z3.Solver()
        z3_vars = {name: z3.Int(name) for name in var_names}
        allowed = dict(z3_vars)
        for eq in eqs:
            if "==" in eq:
                lhs, rhs = eq.split("==", 1)
                solver.add(eval(lhs, {"__builtins__": {}}, allowed) == eval(rhs, {"__builtins__": {}}, allowed))
            elif "!=" in eq:
                lhs, rhs = eq.split("!=", 1)
                solver.add(eval(lhs, {"__builtins__": {}}, allowed) != eval(rhs, {"__builtins__": {}}, allowed))
            elif "<=" in eq:
                lhs, rhs = eq.split("<=", 1)
                solver.add(eval(lhs, {"__builtins__": {}}, allowed) <= eval(rhs, {"__builtins__": {}}, allowed))
            elif ">=" in eq:
                lhs, rhs = eq.split(">=", 1)
                solver.add(eval(lhs, {"__builtins__": {}}, allowed) >= eval(rhs, {"__builtins__": {}}, allowed))
        if solver.check() == z3.sat:
            model = solver.model()
            return "Z3 SAT: " + ", ".join(f"{d.name()}={model[d]}" for d in model.decls())
        return "Z3 UNSAT"

    if op == "rsa_crack" and gmpy2 is not None:
        # Payload "n,e,c" for small-e or Fermat factorization
        parts = [int(p.strip(), 0) for p in raw_expr.split(",") if p.strip()]
        if len(parts) >= 3:
            n, e, c = parts[0], parts[1], parts[2]
            if e <= 17:
                root, exact = gmpy2.iroot(c, e)
                if exact:
                    return f"Small-e (e={e}) exact root m={int(root)}"
            a = gmpy2.isqrt(n) + 1
            for _ in range(50000):
                b2 = a * a - n
                b, exact = gmpy2.isqrt_rem(b2)
                if exact == 0:
                    p, q = int(a - b), int(a + b)
                    phi = (p - 1) * (q - 1)
                    d = int(gmpy2.invert(e, phi))
                    m = int(pow(c, d, n))
                    return f"Fermat factor: p={p}, q={q}, d={d}, m={m}"
                a += 1
        return "RSA quick-check found no small-e or close-prime factor"

    if op == "disasm":
        if capstone is None:
            return "capstone not installed in Proot"
        arch_hint = str(payload.get("vars", "arm64")).strip().lower()
        clean_hex = "".join(c for c in raw_expr if c in "0123456789abcdefABCDEF")
        if len(clean_hex) < 2 or len(clean_hex) % 2 != 0:
            return "Capstone disasm requires even-length hex bytes"
        raw_bytes = bytes.fromhex(clean_hex)
        if arch_hint in ("x86_64", "amd64", "x64"):
            md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        elif arch_hint in ("arm", "arm32"):
            md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
        else:
            md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
        insns = [f"0x{i.address:x}: {i.mnemonic} {i.op_str}".strip() for i in md.disasm(raw_bytes, 0x1000)]
        return " | ".join(insns) if insns else "No valid instructions decoded"

    if "=" in raw_expr and "==" not in raw_expr:
        lhs, rhs = raw_expr.split("=", 1)
        expr_obj = sp.sympify(lhs, locals=local_syms) - sp.sympify(rhs, locals=local_syms)
    else:
        expr_obj = sp.sympify(raw_expr, locals=local_syms)

    if op in ("steps", "solve", "diff", "integrate", "factor"):
        steps, res = build_steps(expr_obj, primary, op)
        return " | ".join(steps) + f" => Result: {res}"
    if op == "expand":
        return str(sp.expand(expr_obj))
    if op == "series":
        return str(sp.series(expr_obj, primary, 0, 6))
    if op == "dsolve":
        f = sp.Function("y")(primary)
        return str(sp.dsolve(expr_obj, f))
    return str(sp.simplify(expr_obj))


def serve_client(conn: socket.socket):
    try:
        chunks = []
        while True:
            data = conn.recv(4096)
            if not data:
                break
            chunks.append(data)
            if b"\n" in data:
                break
        raw = b"".join(chunks).decode("utf-8", errors="replace").strip()
        if not raw:
            return
        payload = json.loads(raw)
        resp = handle_request(payload)
        conn.sendall((resp + "\n").encode("utf-8"))
    except Exception as exc:
        try:
            conn.sendall((f"MathsDaemon error: {exc}\n").encode("utf-8"))
        except Exception:
            pass
    finally:
        conn.close()


def main():
    if os.path.exists(SOCK_PATH):
        os.unlink(SOCK_PATH)
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(SOCK_PATH)
    os.chmod(SOCK_PATH, 0o666)
    srv.listen(16)
    while True:
        conn, _ = srv.accept()
        threading.Thread(target=serve_client, args=(conn,), daemon=True).start()


if __name__ == "__main__":
    main()
