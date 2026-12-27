"""Native packet and state writers. Refuse unreviewed changes in the generator output."""
from hashlib import sha256

expected = {
    '8221DF98': '9a36219f5ac289c6', '8221C908': '9233886c5f40cdf5',
    '8221D2E0': '8ac6796bb599d794', '821B7020': '14d5417a4a9d1707',
    '8221F478': 'd9c258a7d34d3c07', '8221E680': '6f587eff2c3f7fa8',
}
writers = {'8221DF98': 'constants', '8221C908': 'state', '8221D2E0': 'fetch'}


def verify(pc, body):
    if sha256(body.encode()).hexdigest()[:16] != expected[pc]:
        raise ValueError(f'Unsupported guest implementation at {pc}')


def transform(pc, body):
    verify(pc, body)
    prologue = 'REX_FUNC_PROLOGUE();'
    if pc in writers:
        gate = '' if pc == '8221C908' else 'fable_n8_crowd::PacketsEnabled() && '
        call = 'fable::commands::emit<fable::commands::Payload::' + writers[pc] + '>(ctx, base)'
        return body.replace(prologue, prologue + '\n\tif (' + gate + call + ') return;')
    if pc == '821B7020':
        a = body.index('// lwz r27,48(r5)')
        b = body.index('loc_821B7124:')
        return body[:a] + 'fable::commands::bindTexture(ctx, base);\n' + body[b:]
    if pc == '8221F478':
        a = body.index('// mr r31,r3')
        b = body.index('// addi r1,r1,128')
        return (body[:a] +
                'fable::commands::restore(ctx, base, ProcessStateTransition_8221E680);\n\t' +
                body[b:])
    if pc == '8221E680':
        # Keep callbacks and the reload of the new value after a callback.
        # Move the existing reads before frame setup; never probe a slot twice.
        a = body.index('// li r10,0')
        b = body.index('// lbz r11,21(r31)')
        body = body[:a] + body[b:]
        return body.replace(prologue, prologue + '''
    ctx.r10.u64 = 0;
    ctx.r11.u64 = REX_LOAD_U32(ctx.r3.u32);
    ctx.r5.u64 = REX_LOAD_U32(ctx.r3.u32 + 4);
    REX_STORE_U8(ctx.r3.u32 + 20, 0);
    if (ctx.r5.u32 == ctx.r11.u32) return;''')
    raise ValueError(pc)
