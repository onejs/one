var e=`
:where(
  button, select, summary,
  input:is([type="button" i], [type="submit" i], [type="reset" i], [type="image" i],
           [type="checkbox" i], [type="radio" i], [type="range" i], [type="color" i],
           [type="file" i]),
  [data-one-ui-control]
) {
  -webkit-user-select: none;
  user-select: none;
}
`;export{e as controlSelectionCss};
