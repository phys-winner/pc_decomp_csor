"""Shows that no lifted body looks at C1 (bit 9 of the x87 status word), the ground of RECOMP_NO_C1.

Follows EAX from every `fnstsw ax` through the control flow of its body to the instructions that overwrite or mask it. The uses that
are left are printed; KNOWN lists the ones that were read by hand. Exit code 1 if there is another one."""
from collections import Counter
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
INSTRUCTION = re.compile(r'/\* 0x([0-9A-F]{8}): (.*?) *\*/')
BODY = re.compile(r'^void (sub_[0-9A-F]+)\(void\) \{(.*?)^\}', re.S | re.M)
STATUS = re.compile(r'\b(eax|ax|ah)\b')
KNOWN = {
    'test bl, ah': 'bl is 1: C0',
    'push eax': 'a bool argument, AL was just set; or the slot of a float that is stored right after',
    'sbb eax, eax': 'only the carry',
    'les eax, ptr [ecx + 0x75]': 'data after a jump table, not code',
    'add eax, 0xc783107b': 'data, not code',
    'end of body': 'the lift stops at a call that does not return',
    'leaves the body': 'a tail jump, the body behind it overwrites eax first',
}


def effect(text):
    """'ends': the value is gone, masked or out of the body; 'goes on'; 'uses': C1 could matter"""
    op, _, operands = text.partition(' ')
    ops = [o.strip() for o in operands.split(',')]
    if not STATUS.search(operands):
        if op in ('call', 'ret', 'retn', 'lahf'):
            return 'ends'
        return 'uses' if op in ('cdq', 'cwde', 'cwd', 'stosd', 'stosw', 'pushal') else 'goes on'
    if op == 'fnstsw':
        return 'ends'               # it has its own walk
    if op in ('test', 'and') and re.fullmatch(r'(0x)?[0-9a-f]+', ops[1]):
        mask = int(ops[1], 0) << (8 if ops[0] == 'ah' else 0)
        return 'uses' if mask & 0x200 else 'ends' if op == 'and' else 'goes on'
    source = ','.join(ops[1:])
    if op in ('mov', 'movzx', 'movsx', 'lea', 'pop') and ops[0] in ('eax', 'ax') and not STATUS.search(source):
        return 'ends'
    if (op in ('xor', 'sub') and ops[0] == ops[1] == 'eax') or (op == 'or' and ops[1] == '0xffffffff'):
        return 'ends'
    return 'uses'


def main():
    count, left = Counter(), {}
    for path in sorted((ROOT / 'generated').glob('*/functions_*.c')):
        for name, body in BODY.findall(path.read_text(errors='replace')):
            if 'fnstsw ax' not in body:
                continue
            code, label = [], {}
            for line in body.split('\n'):
                here = re.match(r'L_([0-9A-F]{8}):', line)
                if here:
                    label[here[1]] = len(code)
                    continue
                code += [[at, text.strip(), []] for at, text in INSTRUCTION.findall(line)]
                target = re.search(r'goto L_([0-9A-F]{8})', line)
                if target and code:
                    code[-1][2].append(target[1])
            for start, (at, text, _) in enumerate(code):
                if text != 'fnstsw ax':
                    continue
                count['fnstsw ax'] += 1
                seen, todo = set(), [start + 1]
                while todo:
                    k = todo.pop()
                    if k in seen:
                        continue
                    seen.add(k)
                    if k >= len(code):
                        left[path.parent.name, at, 'end of body'] = name
                        continue
                    where, text, targets = code[k]
                    what = effect(text)
                    if what == 'uses':
                        left[path.parent.name, at, text] = name
                    if what != 'goes on':
                        continue
                    if text[0] == 'j':
                        todo += [label[t] for t in targets if t in label]
                        if not targets or any(t not in label for t in targets):
                            left[path.parent.name, at, 'leaves the body'] = name
                    if not text.startswith('jmp'):
                        todo.append(k + 1)
    unknown = [(key, name) for key, name in left.items() if key[2] not in KNOWN]
    print(count['fnstsw ax'], 'status words in AX,', len(left), 'uses of other bits than C0, C2, C3 left:')
    for use, n in Counter(key[2] for key in left).most_common():
        print(f'{n:4} {use}: {KNOWN.get(use, "NOT KNOWN")}')
    for key, name in unknown:
        print('not known:', *key, 'in', name)
    return bool(unknown)


if __name__ == '__main__':
    sys.exit(main())
