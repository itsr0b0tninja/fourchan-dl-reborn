// Live BitSocial gateway shape probe. No archive, no dependencies.
const key='12D3KooWJkJYkuVbJQhapcVGpo8oNmsXsKmFRrFqc1SHezZW9fX8';
const gateway='https://gateway.routing.lol';
const rootCid='QmZZWPcRrFaq1UafAMUJXFbk2s7xMWUnYWzRGmN4pUwiYE';
async function getJson(path){
  const res=await fetch(gateway+path, {signal:AbortSignal.timeout(25000), headers:{Accept:'application/json'}});
  const body=await res.text();
  console.log('GET '+path,JSON.stringify({status:res.status,contentType:res.headers.get('content-type'),length:body.length,first:body.slice(0,120)}));
  if(!res.ok)throw new Error('HTTP '+res.status+' '+path);
  return JSON.parse(body);
}
const community=await getJson('/ipns/'+key);
console.log('COMMUNITY',JSON.stringify({
 keys:Object.keys(community),
 name:community.name,title:community.title,updatedAt:community.updatedAt,
 postsKeys:Object.keys(community.posts??{}),
 pagesKeys:Object.keys(community.posts?.pages??{}),
 pageCids:community.posts?.pageCids,
}));
const a=community.posts?.pages?.active ?? community.posts?.pages?.new ?? community.posts?.pages?.hot;
console.log('FIRST_PAGE',JSON.stringify({keys:Object.keys(a??{}),count:a?.comments?.length,
 first:a?.comments?.[0],nextCid:a?.nextCid}).slice(0,2400));
const post=await getJson('/ipfs/'+rootCid);
console.log('THREAD_RAW',JSON.stringify({
 keys:Object.keys(post),
 commentKeys:Object.keys(post.comment??{}),
 updateKeys:Object.keys(post.commentUpdate??{}),
 cid:post.commentUpdate?.cid,
 title:post.comment?.title,
 link:post.comment?.link,
 repliesKeys:Object.keys(post.commentUpdate?.replies??{}),
 repliesSorts:Object.keys(post.commentUpdate?.replies?.pages??{}),
}).slice(0,1600));
const next=a?.nextCid;
if(next){
 const page=await getJson('/ipfs/'+next);
 console.log('NEXT_PAGE',JSON.stringify({keys:Object.keys(page),numComments:page.comments?.length,
 firstKeys:Object.keys(page.comments?.[0]??{}),next:page.nextCid}).slice(0,1500));
}
if(!a?.comments?.length||!post.comment?.title)throw new Error('Live gateway did not return verified board/thread content');
console.log('DIRECT_LIVE_GATEWAY_PROVEN');
