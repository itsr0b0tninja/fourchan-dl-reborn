import PKC from '@pkcprotocol/pkc-js';
const start = Date.now();
const opts = {
  ipfsGatewayUrls: ['https://ipfsgateway.xyz','https://gateway.routing.lol','https://gateway.routerofbitsocial.xyz'],
  pubsubKuboRpcClientsOptions: ['https://pubsubprovider.xyz/api/v0','https://pubsub.routing.lol/api/v0'],
  httpRoutersOptions: ['https://peers.pleb.bot','https://routing.lol','https://routerofbitsocial.xyz','https://bsotracker.online'],
  resolveAuthorNames: false,
};
const timeout = (promise, ms, label) => Promise.race([
  promise,
  new Promise((_, reject) => setTimeout(() => reject(new Error(label+' exceeded '+ms+'ms')),ms))
]);
let pkc;
try {
  console.log('PROBE protocol gateway mode with live P2P community public key');
  pkc = await timeout(PKC(opts), 30000, 'PKC init');
  console.log('PKC created in',Date.now()-start,'ms');
  pkc.on?.('error', (e) => console.log('client error', e?.code || e?.message || String(e)));
  const address = 'random-nsfw.bso';
  const publicKey = '12D3KooWJkJYkuVbJQhapcVGpo8oNmsXsKmFRrFqc1SHezZW9fX8';
  const community = await timeout(pkc.getCommunity({ name:address, publicKey, abortSignal:AbortSignal.timeout(80000) }),85000,'getCommunity');
  console.log('Community loaded',JSON.stringify({
    title: community.title, address: community.address, createdAt: community.createdAt,
    updatedAt: community.updatedAt, postsSorts: Object.keys(community.posts?.pages??{}),
    pageCids: Object.keys(community.posts?.pageCids??{}),
  }));
  const pages = community.posts;
  let page = pages?.pages?.new;
  if (!page && pages?.pageCids?.new) page = await timeout(pages.getPage({cid:pages.pageCids.new}),30000,'getPage(new)');
  if (!page) page = pages?.pages?.active;
  if (!page && pages?.pageCids?.active) page = await timeout(pages.getPage({cid:pages.pageCids.active}),30000,'getPage(active)');
  if (!page) page = pages?.pages?.hot;
  const comments = page?.comments??[];
  console.log('Live page info',JSON.stringify({sorts:Object.keys(pages?.pages??{}),pageKeys:Object.keys(page??{}),commentKeys:Object.keys(comments[0]??{})}));
  // Check whether plain Qt5 HTTPS can retrieve the same current record
  // without using the PKC.js libp2p/client transport.
  const gatewayHosts = ['https://ipfsgateway.xyz','https://gateway.routing.lol','https://gateway.routerofbitsocial.xyz'];
  const rawAttempts = await Promise.all(gatewayHosts.map(async (base) => {
    try {
      const raw = await fetch(base + '/ipns/' + publicKey, {signal:AbortSignal.timeout(9000)});
      const data = await raw.text();
      return {base,status:raw.status,type:raw.headers.get('content-type'),length:data.length,first:data.slice(0,100)};
    } catch(e) { return {base,error:e?.message}; }
  }));
  console.log('Direct IPNS gateway attempts',JSON.stringify(rawAttempts));
  console.log('Live board page',JSON.stringify({count:comments.length,firstCids:comments.slice(0,4).map(c=>c.cid),nextCid:page?.nextCid}));
  if (!comments.length) throw new Error('live board returned zero visible posts; cannot prove feed');
  const comment=await timeout(pkc.getComment({cid:comments[0].cid}),45000,'getComment');
  console.log('Live thread',JSON.stringify({cid:comment.cid,title:comment.title,link:comment.link,repliesSorts:Object.keys(comment.replies?.pages??{}),replyCount:comment.replyCount}));
  console.log('LIVE_PROTOCOL_PROVEN', Date.now()-start, 'ms');
} catch(e) {
  console.error('LIVE_PROTOCOL_FAILED', e?.stack||e?.message||String(e));
  process.exitCode=1;
} finally {
  try{await timeout(Promise.resolve(pkc?.destroy?.()),8000,'destroy');}catch(e){console.log('close error',e?.message);}
  setTimeout(()=>process.exit(process.exitCode??0),1500).unref();
}
