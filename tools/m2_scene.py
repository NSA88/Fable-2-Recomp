"""Guarded post-generation pass. Only modify copies, never the generator output."""
import hashlib

expected = dict(zip("""
82C6F848 82C6FC18 82C6F840 8221CF78 82AB7CD0 82B4EC90 82B4EBF0 82B4EF10
82242C18 8228E688 82AA4480 82AA4AC0 82AA4C40 8228FC18 82AA4E08 82AA4F38
""".split(), """
900f0cf74547d4e6 16f67cf23c107e1a 49e7cfbb1ea6af73 d75925ddedbd2f4a
7439f0715a2fab50 1454a669d6ae3f08 18c6c5b7ed6afb11 a9977a3d1d858bd3
e0b8d5e8e23ef612 9d2ac2fbc7cec748 c5b646f6a729228b eb604d3d11ea80fa
7f8acc4cbb141902 c95c72d96e18b0ce 018877fa616ae339 e457f19c34c89fd9
""".split(), strict=True))
targets = ['82C6F848', '82C6FC18', '8221CF78', '82AB7CD0', '82242C18']


def verify(pc, body):
    if hashlib.sha256(body.encode()).hexdigest()[:16] != expected[pc]:
        raise ValueError(f'Unsupported guest implementation at {pc}')


def transform(pc, body, trace=False):
    verify(pc, body)
    prologue = 'REX_FUNC_PROLOGUE();'
    if pc == '82C6F848':
        setup = 'fable::scene::ResourcePoll resource;'
        if trace:
            setup += '\n\tauto started = rm1::now();'
            body = body.replace('// addi r1,r1,96', '''if (resource.retries)
        rm1::event(31, resource.retries, resource.sleeps, resource.signals,
                   uint32_t(rm1::now()-started), ctr.u32, ctx.r3.u32);
    // addi r1,r1,96''')
        body = body.replace(prologue, prologue + '\n\t' + setup)
        body = body.replace('loc_82C6F874:', 'loc_82C6F874:\n\tresource.retry(base, ctx.r31.u32, ctr.u32);')
        return body.replace('REX_CALL_INDIRECT_FUNC(ctr.u32);', 'fable::scene::poll(ctx, base, ctr.u32);')
    if pc == '82C6FC18':
        store = 'REX_STORE_U32(ctx.r11.u32 + 48, ctx.r10.u32);'
        return body.replace(store, store + '''
    if (ctx.r10.u32) rex::thread::GuestSignal::Notify(REX_RAW_ADDR(ctx.r11.u32 + 48));''')
    if pc == '8221CF78':
        # Move the slot read ahead of the frame setup. Reuse it even on a miss.
        body = body.replace(prologue, prologue + '''
    const uint64_t slot = ctx.r3.u64 + uint32_t((ctx.r4.u32 + 38) * 4);
    const auto handle = REX_LOAD_U32(slot);
    if (handle) {
        ctx.r3.u64 = slot;
        return;
    }''')
        return body.replace('ctx.r10.u64 = REX_LOAD_U32(ctx.r11.u32 + ctx.r31.u32);',
                            'ctx.r10.u64 = handle;', 1)
    if pc == '82AB7CD0':
        a, b = body.index('// srawi r11,r4,31'), body.index('// li r3,240')
        code = 'fable::scene::prepare(ctx, base);'
        if trace:
            code = 'auto started=rm1::now(); ' + code + ' auto dispatched=rm1::now();'
            body = body.replace('__restgprlr_27(ctx, base);', '''auto elapsed = rm1::now()-started;
    if (elapsed >= 100) rm1::event(33, uint32_t(elapsed), uint32_t(dispatched-started));
    __restgprlr_27(ctx, base);''')
        return body[:a] + code + '\n\t' + body[b:]
    if pc == '82242C18':
        call = 'sub_8228E688(ctx, base);'
        code = 'if (!fable::scene::sortDraws(ctx, base)) ' + call
        if trace:
            code = '''{ auto t = rm1::now(); auto count = ctx.r5.u32;
        bool native = fable::scene::sortDraws(ctx, base);
        if (!native) sub_8228E688(ctx, base);
        rm1::event(32, uint32_t(rm1::now()-t), count, native);
    }'''
        body = body.replace(call, code)
        return body.replace('loc_82242D98:', '\tif (!fable::scene::packPrefix(ctx, base)) goto loc_82242DF8;\nloc_82242D98:')
    raise ValueError(pc)
